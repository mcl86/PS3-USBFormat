/* ntfs-3g device operations over one partition of the disk that diskio.h reads and writes. */
#include "config.h"
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include "types.h"
#include "device.h"
#include "endians.h"
#ifdef __PPU__
_Static_assert(__BYTE_ORDER == __BIG_ENDIAN, "ntfs code must see a big-endian CPU");
#endif
#include "ff.h"
#include "diskio.h"

uint32_t ntfs_part_start, ntfs_part_size;	/* sectors */
static s64 pos;

static s64 io(char *buf, s64 count, s64 off, int wr)
{
	static unsigned char tmp[32768];
	s64 end = (s64)ntfs_part_size * 512, done = 0;
	if (off < 0 || count < 0 || off > end) { errno = EINVAL; return -1; }
	if (count > end - off) count = end - off;
	while (done < count) {
		uint32_t sec = (off + done) / 512, skip = (off + done) % 512;
		s64 len = count - done;
		uint32_t n;
		if (len > (s64)sizeof tmp - skip) len = sizeof tmp - skip;
		n = (skip + len + 511) / 512;
		if ((!wr || skip || len % 512) && disk_read(0, tmp, ntfs_part_start + sec, n) != RES_OK) goto fail;
		if (wr) {
			memcpy(tmp + skip, buf + done, len);
			if (disk_write(0, tmp, ntfs_part_start + sec, n) != RES_OK) goto fail;
		} else
			memcpy(buf + done, tmp + skip, len);
		done += len;
	}
	return done;
fail:
	errno = EIO;
	return -1;
}
static int d_open(struct ntfs_device *d, int f) { (void)f; NDevSetOpen(d); NDevSetBlock(d); pos = 0; return 0; }
static int d_close(struct ntfs_device *d) { NDevClearOpen(d); return 0; }
static s64 d_seek(struct ntfs_device *d, s64 o, int w)
{
	pos = w == SEEK_SET ? o : w == SEEK_CUR ? pos + o : (s64)ntfs_part_size * 512 + o;
	return pos;
}
static s64 d_read(struct ntfs_device *d, void *b, s64 n) { s64 r = io(b, n, pos, 0); if (r > 0) pos += r; return r; }
static s64 d_write(struct ntfs_device *d, const void *b, s64 n) { s64 r = io((char *)b, n, pos, 1); if (r > 0) pos += r; return r; }
static s64 d_pread(struct ntfs_device *d, void *b, s64 n, s64 o) { return io(b, n, o, 0); }
static s64 d_pwrite(struct ntfs_device *d, const void *b, s64 n, s64 o) { return io((char *)b, n, o, 1); }
static int d_sync(struct ntfs_device *d) { return 0; }
static int d_stat(struct ntfs_device *d, struct stat *s) { memset(s, 0, sizeof *s); s->st_mode = S_IFBLK; return 0; }
static int d_ioctl(struct ntfs_device *d, unsigned long r, void *a) { errno = EOPNOTSUPP; return -1; }
struct ntfs_device_operations ntfs_device_unix_io_ops = {
	d_open, d_close, d_seek, d_read, d_write, d_pread, d_pwrite, d_sync, d_stat, d_ioctl
};

#ifdef __PPU__
/* POSIX calls that the PS3 C library lacks. */
#include <stdlib.h>
#include <sys/time.h>
long random(void) { return (long)((rand() & 0xFFFF) << 16 | (rand() & 0xFFFF)); }
void srandom(unsigned s) { struct timeval t; gettimeofday(&t, NULL); srand(s ^ t.tv_sec ^ t.tv_usec); }
unsigned arc4random(void) { static int seeded; if (!seeded++) srandom(0); return random(); }
int major(int d) { return 0; }
int minor(int d) { return 0; }
int makedev(int a, int b) { return 0; }
int getuid(void) { return 0; }
int getgid(void) { return 0; }
void *getpwnam(const char *n) { return NULL; }
void *getpwuid(int u) { return NULL; }
void *getgrnam(const char *n) { return NULL; }
void *getgrgid(int g) { return NULL; }
long sysconf(int n) { return 4096; }
char *basename(char *p) { char *s = strrchr(p, '/'); return s ? s + 1 : p; }
#endif

#include <stdarg.h>
#include <stdio.h>
#include "logging.h"
char ntfs_last_error[200];	/* last error from mkntfs, shown on screen */

int fmt_log(const char *fn, const char *file, int line, u32 level, void *data, const char *format, va_list args)
{
	int e = errno;
	if (level & (NTFS_LOG_LEVEL_ERROR | NTFS_LOG_LEVEL_PERROR | NTFS_LOG_LEVEL_CRITICAL)) {
		char m[160];
		vsnprintf(m, sizeof m, format, args);
		m[strcspn(m, "\n")] = 0;
		snprintf(ntfs_last_error, sizeof ntfs_last_error, "%s: %s (errno %d)", fn, m, e);
		FILE *f = fopen("/dev_hdd0/tmp/usbformat.log", "a");
		if (f) {
			fprintf(f, "%s\n", ntfs_last_error);
			fclose(f);
		}
	}
	return 0;
}
