/* Reads partition table, file system, label, serial and dates. Read-only. */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "ff.h"
#include "diskio.h"
#include "info.h"

static uint32_t le(const BYTE *p, int n) { uint32_t v = 0; while (n--) v = v << 8 | p[n]; return v; }
static uint64_t le64(const BYTE *p) { return le(p, 4) | (uint64_t)le(p + 4, 4) << 32; }
static int rd(BYTE *b, uint64_t sec, unsigned n) { return sec <= 0xFFFFFFFFu && disk_read(0, b, sec, n) == RES_OK; }

static void utf16(char *out, size_t max, const BYTE *p, int chars)
{
	size_t n = 0;
	int i;
	for (i = 0; i < chars && n + 3 < max; i++) {
		unsigned c = le(p + 2 * i, 2);
		if (c < 0x80) out[n++] = c;
		else if (c < 0x800) { out[n++] = 0xC0 | c >> 6; out[n++] = 0x80 | (c & 63); }
		else out[n++] = '?';
	}
	out[n] = 0;
}

/* One MFT record with its update sequence applied. */
static int mft(BYTE *r, uint64_t lba, int size)
{
	int i, n, off;
	if (size < 1024 || size > 4096 || !rd(r, lba, size / 512) || memcmp(r, "FILE", 4))
		return 0;
	off = le(r + 4, 2);
	n = le(r + 6, 2);
	for (i = 1; i < n && i * 512 <= size && off + 2 * i + 1 < size; i++)
		memcpy(r + i * 512 - 2, r + off + 2 * i, 2);
	return 1;
}

static const BYTE *attr(const BYTE *r, int size, uint32_t type, uint32_t *len)
{
	uint32_t o = le(r + 20, 2);
	while (o + 24 <= (uint32_t)size && le(r + o, 4) != 0xFFFFFFFF) {
		uint32_t l = le(r + o + 4, 4);
		if (!l || o + l > (uint32_t)size)
			break;
		if (le(r + o, 4) == type && !r[o + 8]) {
			uint32_t v = le(r + o + 20, 2);
			*len = le(r + o + 16, 4);
			return v + *len <= l ? r + o + v : NULL;
		}
		o += l;
	}
	return NULL;
}

static void ntfs_info(const BYTE *bs, uint64_t start, FsInfo *o)
{
	static BYTE r[4096];
	unsigned spc = bs[13] > 0x80 ? 1u << (256 - bs[13]) : bs[13];
	int rs = (signed char)bs[64], size = rs < 0 ? 1 << -rs : rs * (int)spc * 512;
	uint64_t table = start + le64(bs + 48) * spc;
	const BYTE *a;
	uint32_t len;

	strcpy(o->fs, "NTFS");
	o->cluster = spc * 512;
	snprintf(o->serial, sizeof o->serial, "%08X%08X", (unsigned)le(bs + 76, 4), (unsigned)le(bs + 72, 4));
	/* creation time of $MFT is the moment of formatting */
	if (mft(r, table, size) && (a = attr(r, size, 0x10, &len)) && len >= 8) {
		time_t t = le64(a) / 10000000 - 11644473600ULL;
		struct tm *tm = gmtime(&t);
		if (tm)
			strftime(o->created, sizeof o->created, "%d.%m.%Y %H:%M UTC", tm);
	}
	if (mft(r, table + 3 * (size / 512), size)) {
		if ((a = attr(r, size, 0x60, &len)))
			utf16(o->label, sizeof o->label, a, len / 2);
		if ((a = attr(r, size, 0x70, &len)) && len >= 10)
			snprintf(o->fs, sizeof o->fs, "NTFS %d.%d", a[8], a[9]);
	}
}

static void fat_info(const BYTE *bs, uint64_t start, int ex, FsInfo *o)
{
	static BYTE d[4096];
	unsigned spc = ex ? 1u << (bs[109] & 15) : bs[13];
	uint64_t root = ex ? start + le(bs + 88, 4) + (uint64_t)(le(bs + 96, 4) - 2) * spc :
		start + le(bs + 14, 2) + bs[16] * le(bs + 36, 4) + (uint64_t)(le(bs + 44, 4) - 2) * spc;
	int i;

	strcpy(o->fs, ex ? "exFAT" : "FAT32");
	o->cluster = spc * 512;
	snprintf(o->serial, sizeof o->serial, "%08X", (unsigned)le(bs + (ex ? 100 : 67), 4));
	if (!spc || !rd(d, root, spc < 8 ? spc : 8))
		return;
	for (i = 0; i < (int)(spc < 8 ? spc : 8) * 512 && d[i]; i += 32) {
		if (ex && d[i] == 0x83) {
			utf16(o->label, sizeof o->label, d + i + 2, d[i + 1] > 11 ? 11 : d[i + 1]);
			break;
		}
		if (!ex && d[i] != 0xE5 && d[i + 11] == 0x08) {
			unsigned t = le(d + i + 22, 2), y = le(d + i + 24, 2);
			snprintf(o->label, sizeof o->label, "%.11s", (const char *)d + i);
			if (y)
				snprintf(o->created, sizeof o->created, "%02u.%02u.%u %02u:%02u UTC", y & 31,
					(y >> 5) & 15, 1980 + (y >> 9), t >> 11, (t >> 5) & 63);
			break;
		}
	}
}

void read_fs_info(uint32_t sectors, FsInfo *o)
{
	static BYTE b[512];
	uint32_t start = 0, size = sectors;

	memset(o, 0, sizeof *o);
	if (!rd(b, 0, 1) || b[510] != 0x55 || b[511] != 0xAA)
		return;
	if (memcmp(b + 3, "NTFS", 4) && memcmp(b + 3, "EXFAT", 5) && memcmp(b + 82, "FAT32", 5)) {
		if (b[450] == 0xEE) {
			strcpy(o->table, "GPT");
			return;
		}
		start = le(b + 454, 4);
		size = le(b + 458, 4);
		if (!b[450] || !size)
			return;
		snprintf(o->table, sizeof o->table, "MBR, 0x%02X", b[450]);
		if (!rd(b, start, 1))
			return;
	}
	o->part_mb = size / 2048;
	if (!memcmp(b + 3, "NTFS", 4)) ntfs_info(b, start, o);
	else if (!memcmp(b + 3, "EXFAT", 5)) fat_info(b, start, 1, o);
	else if (!memcmp(b + 82, "FAT32", 5)) fat_info(b, start, 0, o);
	else if (!memcmp(b + 54, "FAT1", 4)) strcpy(o->fs, "FAT12/16");
}
