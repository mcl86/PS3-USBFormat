#include <stdint.h>
enum { FT_FAT32, FT_EXFAT, FT_NTFS, FMT_CANCELLED = -2 };
int format_disk(uint32_t sectors, int fs, int full, int (*progress)(int percent));
