#include <stdint.h>
typedef struct {
	char fs[40], label[48], created[40], serial[24], table[32];
	unsigned cluster, part_mb;
} FsInfo;
void read_fs_info(uint32_t sectors, FsInfo *out);
