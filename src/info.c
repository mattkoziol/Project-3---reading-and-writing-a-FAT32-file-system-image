#include "fat32.h"

/* info: print key values parsed from the boot sector */
void cmd_info(void)
{
    uint32_t data_sectors = bpb.BPB_TotSec32 - first_data_sector();
    uint32_t total_clusters = data_sectors / bpb.BPB_SecPerClus;
    uint32_t fat_entries = (bpb.BPB_FATSz32 * bpb.BPB_BytsPerSec) / 4;
    unsigned long image_size = (unsigned long)bpb.BPB_TotSec32 * bpb.BPB_BytsPerSec;

    printf("Position of root cluster: %u\n", bpb.BPB_RootClus);
    printf("Bytes per sector: %u\n", bpb.BPB_BytsPerSec);
    printf("Sectors per cluster: %u\n", bpb.BPB_SecPerClus);
    printf("Total # of clusters in data region: %u\n", total_clusters);
    printf("# of entries in one FAT: %u\n", fat_entries);
    printf("Size of image (in bytes): %lu\n", image_size);
}