#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "ff.h"
#include "diskio.h"
#include "fmt.h"
#include "info.h"
static int fd; static uint32_t total;
DSTATUS disk_initialize(BYTE d) { return 0; }
DSTATUS disk_status(BYTE d) { return 0; }
DRESULT disk_read(BYTE d, BYTE *b, LBA_t s, UINT n) { return pread(fd, b, n * 512UL, s * 512ULL) == n * 512L ? RES_OK : RES_ERROR; }
DRESULT disk_write(BYTE d, const BYTE *b, LBA_t s, UINT n) { return pwrite(fd, b, n * 512UL, s * 512ULL) == n * 512L ? RES_OK : RES_ERROR; }
DRESULT disk_ioctl(BYTE d, BYTE c, void *b)
{
	if (c == GET_SECTOR_COUNT) *(LBA_t *)b = total;
	if (c == GET_SECTOR_SIZE) *(WORD *)b = 512;
	if (c == GET_BLOCK_SIZE) *(DWORD *)b = 2048;
	return RES_OK;
}
int main(int c, char **v)
{
	fd = open(v[1], O_RDWR | O_CREAT, 0644);
	total = atoi(v[2]) * 2097152u;
	if (ftruncate(fd, total * 512ULL)) return 1;
	for (int i = 3; i < c; i++)
		{ FsInfo n; printf("result %d\n", format_disk(total, atoi(v[i]), 0, 0)); read_fs_info(total, &n); printf("%s | %s | %s | %s | %u | %s\n", n.fs, n.label, n.created, n.serial, n.cluster, n.table); }
	return 0;
}
