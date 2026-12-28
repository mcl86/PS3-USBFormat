/* USB partition and format tool for PS3 (CFW / HEN). Only USB storage IDs are ever opened. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <malloc.h>
#include <io/pad.h>
#include <sysutil/sysutil.h>
#include <ppu-lv2.h>
#include <sys/process.h>
SYS_PROCESS_PARAM(1001, 0x100000)	/* mkntfs needs more than the default stack */
#include <lv2/syscalls.h>
#include "ff.h"
#include "diskio.h"
#include "fmt.h"
#include "ui.h"

#include <rsx/rsx.h>
#include <sysutil/video.h>

#define CB_SIZE   0x100000
#define HOST_SIZE (32 * 1024 * 1024)

/* Screen handling follows the PSL1GHT videoTest sample: two buffers drawn by the CPU. */
static gcmContextData *context;
static u32 display_width, display_height;
static u32 *buffers[2];
static u32 *canvas;	/* frame is composed here, then copied to video memory */
static int curr_fb;

/* Reported by /status so a stuck screen loop can be located from the browser. */
static volatile int stage, frames, video_error, last_flip;

static void wait_rsx_idle(void)
{
	u32 label = 1;
	rsxSetWriteBackendLabel(context, 255, label);
	rsxSetWaitLabel(context, 255, label);
	label++;
	rsxSetWriteBackendLabel(context, 255, label);
	rsxFlushBuffer(context);
	while (*(vu32 *)gcmGetLabelAddress(255) != label)
		usleep(30);
}

static int init_video(void)
{
	videoState state;
	videoResolution res;
	videoConfiguration config;
	void *host = memalign(1024 * 1024, HOST_SIZE);
	int i;

	if (!host)
		return 1;
	rsxInit(&context, CB_SIZE, HOST_SIZE, host);
	if (!context)
		return 2;
	if (videoGetState(0, 0, &state) != 0 || videoGetResolution(state.displayMode.resolution, &res) != 0)
		return 3;
	memset(&config, 0, sizeof config);
	config.resolution = state.displayMode.resolution;
	config.format = VIDEO_BUFFER_FORMAT_XRGB;
	config.pitch = res.width * sizeof(u32);
	config.aspect = state.displayMode.aspect;
	wait_rsx_idle();
	if (videoConfigure(0, &config, NULL, 0) != 0)
		return 4;
	gcmSetFlipMode(GCM_FLIP_VSYNC);
	display_width = res.width;
	display_height = res.height;
	for (i = 0; i < 2; i++) {
		u32 offset;
		buffers[i] = (u32 *)rsxMemalign(64, display_width * display_height * sizeof(u32));
		if (!buffers[i] || rsxAddressToOffset(buffers[i], &offset) != 0 ||
		    gcmSetDisplayBuffer(i, offset, display_width * sizeof(u32), display_width, display_height) != 0)
			return 5;
	}
	canvas = malloc(display_width * display_height * sizeof(u32));
	if (!canvas)
		return 6;
	gcmResetFlipStatus();
	return 0;
}

static void flip(int id)
{
	last_flip = gcmSetFlip(context, id);
	if (last_flip == 0) {
		rsxFlushBuffer(context);
		gcmSetWaitFlip(context);
	}
}

/* Gives up after one second, so that START keeps working even if flips stall. */
static void wait_flip(void)
{
	int i;
	for (i = 0; i < 5000 && gcmGetFlipStatus() != 0; i++)
		usleep(200);
	gcmResetFlipStatus();
}


/* lv2 storage syscalls and info layout as in webMAN MOD's storage.h */
typedef struct {
	u8 head[40];
	u64 total_sectors;
	u32 sector_size, unknown;
	u8 writable, pad[7];
} __attribute__((packed)) DevInfo;

static int sys_open(u64 id, int *fd) { lv2syscall4(600, id, 0, (u64)fd, 0); return_to_user_prog(int); }
static int sys_close(int fd) { lv2syscall1(601, fd); return_to_user_prog(int); }
static int sys_info(u64 id, DevInfo *i) { lv2syscall2(609, id, (u64)i); return_to_user_prog(int); }
static int sys_rw(int call, int fd, u32 start, u32 count, void *buf, u32 *done)
{
	lv2syscall7(call, fd, 0, start, count, (u64)buf, (u64)done, 0);
	return_to_user_prog(int);
}

typedef struct { u64 id; u32 sectors; int port; } Usb;
static Usb usb[8];
static int usb_count, dev_fd = -1, io_error;
static u32 dev_sectors;
static u8 bounce[65536] __attribute__((aligned(128)));

static DRESULT transfer(int call, u8 *buf, u32 s, u32 n)
{
	while (n) {
		u32 step = n > 128 ? 128 : n, done = 0;
		int r;
		if (s >= dev_sectors || step > dev_sectors - s)
			return RES_PARERR;
		if (call == 603)
			memcpy(bounce, buf, step * 512);
		r = sys_rw(call, dev_fd, s, step, bounce, &done);
		if (r != 0 || done != step) {
			io_error = r;
			return RES_ERROR;
		}
		if (call == 602)
			memcpy(buf, bounce, step * 512);
		buf += step * 512;
		s += step;
		n -= step;
	}
	return RES_OK;
}
DSTATUS disk_initialize(BYTE d) { return dev_fd < 0 ? STA_NOINIT : 0; }
DSTATUS disk_status(BYTE d) { return dev_fd < 0 ? STA_NOINIT : 0; }
DRESULT disk_read(BYTE d, BYTE *b, LBA_t s, UINT n) { return transfer(602, b, s, n); }
DRESULT disk_write(BYTE d, const BYTE *b, LBA_t s, UINT n) { return transfer(603, (u8 *)b, s, n); }
DRESULT disk_ioctl(BYTE d, BYTE cmd, void *b)
{
	if (cmd == GET_SECTOR_COUNT) *(LBA_t *)b = dev_sectors;
	if (cmd == GET_SECTOR_SIZE) *(WORD *)b = 512;
	if (cmd == GET_BLOCK_SIZE) *(DWORD *)b = 2048;
	return RES_OK;
}

static void scan(void)
{
	int i;
	usb_count = 0;
	for (i = 0; i < 8; i++) {
		u64 id = i < 6 ? 0x010300000000000AULL + i : 0x010300000000001FULL + i - 6;
		DevInfo info;
		memset(&info, 0, sizeof info);
		if (sys_info(id, &info) != 0 || info.sector_size != 512 || info.total_sectors < 65536 ||
		    info.total_sectors > 0xFFFFFFFFULL)
			continue;
		usb[usb_count].id = id;
		usb[usb_count].sectors = info.total_sectors;
		usb[usb_count++].port = i;
	}
}

#include "nav.h"

static volatile int running = 1;
static int dirty = 1, menu_open;
static Ui ui;
extern char ntfs_last_error[];

static void on_sysutil(u64 status, u64 param, void *data)
{
	if (status == SYSUTIL_EXIT_GAME)
		running = 0;
	else if (status == SYSUTIL_MENU_OPEN)
		menu_open = 1;
	else if (status == SYSUTIL_MENU_CLOSE)
		menu_open = 0;
	dirty = 1;
}

static void render(void)
{
	if (dirty) {	/* redraw only after a change; otherwise the last picture is shown again */
		ui_draw(&ui, canvas, display_width, display_height);
		dirty = 0;
	}
	wait_flip();
	memcpy(buffers[curr_fb], canvas, display_width * display_height * sizeof(u32));
	flip(curr_fb);
	curr_fb ^= 1;
}

static void log_line(const char *what, int n, int code)
{
	FILE *f = fopen("/dev_hdd0/tmp/usbformat.log", "a");
	if (f) {
		fprintf(f, "%s %d: 0x%08X\n", what, n, (unsigned)code);
		fclose(f);
	}
}

#define LANG_FILE "/dev_hdd0/game/USBFMT001/USRDIR/lang.txt"

/* Saved choice if there is one, otherwise Russian on a Russian console, else English. */
static int load_language(void)
{
	char c = 0;
	s32 system = 1;
	FILE *f = fopen(LANG_FILE, "r");
	if (f) {
		c = fgetc(f);
		fclose(f);
		if (c == 'r' || c == 'e')
			return c == 'r';
	}
	return sysUtilGetSystemParamInt(SYSUTIL_SYSTEMPARAM_ID_LANG, &system) == 0 && system == 8;
}

static void save_language(int ru)
{
	FILE *f = fopen(LANG_FILE, "w");
	if (f) {
		fputs(ru ? "ru" : "en", f);
		fclose(f);
	}
}

static void rescan(void)
{
	int i;
	scan();
	ui.count = usb_count > 4 ? 4 : usb_count;	/* four fit on screen */
	ui.sel = ui.dcur = ui.right = ui.on_lang = 0;
	for (i = 0; i < ui.count; i++) {
		memset(&ui.d[i], 0, sizeof ui.d[i]);
		ui.d[i].sectors = usb[i].sectors;
		ui.d[i].port = usb[i].port;
		dev_sectors = usb[i].sectors;
		if (sys_open(usb[i].id, &dev_fd) != 0) {
			dev_fd = -1;
			ui.d[i].no_access = 1;
			continue;
		}
		read_fs_info(usb[i].sectors, &ui.d[i].fsi);
		sys_close(dev_fd);
		dev_fd = -1;
	}
}

static unsigned read_pad(void)
{
	static unsigned state;
	padInfo pi;
	padData pad;
	int i;
	ioPadGetInfo(&pi);
	for (i = 0; i < MAX_PADS; i++)
		if (pi.status[i] && ioPadGetData(i, &pad) == 0 && pad.len > 0) {
			state = pad.BTN_UP | pad.BTN_DOWN << 1 | pad.BTN_LEFT << 2 | pad.BTN_RIGHT << 3 |
				pad.BTN_TRIANGLE << 4 | pad.BTN_CROSS << 5 | pad.BTN_START << 6 | pad.BTN_CIRCLE << 8;
			break;
		}
	return state;
}

static void do_format(void)
{
	Usb u = usb[ui.sel];
	DevInfo info;
	int r = -1, fs = ui.fs, sel = ui.sel;
	char msg[240];
	unsigned color;

	ui.msg[0] = 0;
	ntfs_last_error[0] = 0;
	ui.progress = 0;
	dirty = 1;
	render();
	/* the same drive must still be there */
	if (sys_info(u.id, &info) == 0 && info.total_sectors == u.sectors && sys_open(u.id, &dev_fd) == 0) {
		dev_sectors = u.sectors;
		io_error = 0;
		r = format_disk(u.sectors, fs, 0, NULL);
		if (r)
			log_line("format error, file system", fs, r);
		sys_close(dev_fd);
		dev_fd = -1;
	}
	if (r == 0) {	/* show 100% for a moment */
		int i;
		ui.progress = 100;
		dirty = 1;
		for (i = 0; i < 90; i++)
			render();
	}
	ui.progress = -1;
	color = r ? 0xFF5A5A : 0x39FF14;
	if (r == 0)
		snprintf(msg, sizeof msg, ui.ru ? "Готово: %s. Отключите накопитель и подключите снова." :
			"Done: %s. Unplug the drive and plug it in again.", fs_name[fs]);
	else
		snprintf(msg, sizeof msg, ui.ru ? "Ошибка %d, устройство 0x%08X. %.150s" : "Error %d, device 0x%08X. %.150s", r, io_error, ntfs_last_error);
	rescan();
	if (sel < ui.count)
		ui.sel = ui.dcur = sel;
	strcpy(ui.msg, msg);
	ui.msg_color = color;
}

int main(void)
{
	unsigned prev = 0;

	if (init_video())
		return 1;
	flip(1);
	ioPadInit(7);
	sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0, on_sysutil, NULL);
	ui.progress = -1;
	rescan();
	ui.ru = load_language();

	while (running) {
		unsigned now, down;
		sysUtilCheckCallback();
		now = read_pad();
		if (menu_open) {	/* the XMB has the pad; only keep drawing under it */
			prev = now;
			render();
			continue;
		}
		down = now & ~prev;
		prev = now;
		if (down) {
			dirty = 1;
			if (ui.confirm) {
				if (down & 12) ui.yes ^= 1;
				if (down & 256) ui.confirm = 0;
				if (down & 32) {
					ui.confirm = 0;
					if (ui.yes) {
						do_format();
						prev = read_pad();
						dirty = 1;
					}
				}
			} else if (down & 64) {
				break;
			} else if (down & 16) {
				rescan();
				ui.msg[0] = 0;
			} else {
				int action = navigate(&ui, down);
				if (action == NAV_LANG) {
					ui.msg[0] = 0;
					save_language(ui.ru);
				} else if (action == NAV_FORMAT) {
					ui.confirm = 1;
					ui.yes = 0;	/* "No" is the default */
				}
			}
		}
		/* A frame every vblank: the XMB overlay is only drawn when frames are flipped. */
		render();
	}
	return 0;
}
