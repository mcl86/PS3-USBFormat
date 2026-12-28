/* One partition over the whole disk (MBR), formatted as FAT32, exFAT or NTFS. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include "ff.h"
#include "diskio.h"
#include "fmt.h"

int ps3_mkntfs(long long start, long long sectors);
extern uint32_t ntfs_part_start, ntfs_part_size;
PARTITION VolToPart[FF_VOLUMES] = { {0, 1}, {0, 2}, {0, 3}, {0, 4} };
DWORD get_fattime(void)
{
	time_t now = time(NULL);
	struct tm *t = gmtime(&now);
	if (!t || t->tm_year < 80)
		return (DWORD)46 << 25 | 1 << 21 | 1 << 16;
	return (DWORD)(t->tm_year - 80) << 25 | (DWORD)(t->tm_mon + 1) << 21 | (DWORD)t->tm_mday << 16 |
	       t->tm_hour << 11 | t->tm_min << 5 | t->tm_sec / 2;
}

static uint32_t le32(const BYTE *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

/* full: overwrite every sector with zeros first. progress returns nonzero to cancel.
 * Returns 0, FMT_CANCELLED, or step * 100 + error. */
int format_disk(uint32_t sectors, int fs, int full, int (*progress)(int percent))
{
	static BYTE work[65536];
	LBA_t table[4] = { 100, 0, 0, 0 };
	uint32_t s, n;
	int r;

	memset(work, 0, sizeof work);
	if (disk_write(0, work, 0, 34) != RES_OK || disk_write(0, work, sectors - 34, 34) != RES_OK)
		return 101;
	if (full)
		for (s = 0; s < sectors; s += n) {
			n = sectors - s < 128 ? sectors - s : 128;
			if (disk_write(0, work, s, n) != RES_OK)
				return 102;
			if (s % 8192 == 0 && progress && progress((uint64_t)s * 100 / sectors))
				return FMT_CANCELLED;
		}
	if ((r = f_fdisk(0, table, work)) != FR_OK)
		return 200 + r;
	if (fs != FT_NTFS) {
		MKFS_PARM p = { (BYTE)(fs == FT_EXFAT ? FM_EXFAT : FM_FAT32), 0, 0, 0, 0 };
		if ((r = f_mkfs("0:", &p, work, sizeof work)) != FR_OK)
			return 300 + r;
		if (fs == FT_FAT32) {	/* a label entry records the creation date */
			static FATFS vol;
			if ((r = f_mount(&vol, "0:", 1)) == FR_OK)
				r = f_setlabel("0:USB");
			f_mount(0, "0:", 0);
			if (r != FR_OK)
				return 500 + r;
		}
	} else {
		if (disk_read(0, work, 0, 1) != RES_OK)
			return 103;
		ntfs_part_start = le32(work + 454);
		ntfs_part_size = le32(work + 458);
		work[450] = 0x07;	/* partition type: NTFS */
		if (disk_write(0, work, 0, 1) != RES_OK)
			return 104;
		if ((r = ps3_mkntfs(ntfs_part_start, ntfs_part_size)) != 0)
			return 400 + r;
	}
	return disk_ioctl(0, CTRL_SYNC, 0) == RES_OK ? 0 : 901;
}
