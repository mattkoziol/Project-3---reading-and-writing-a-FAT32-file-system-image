#include "fat32.h"
#include <string.h>

FILE *img_fp = NULL;
BPB bpb;
char img_name[256];
uint32_t cwd_cluster = 0;
char cwd_path[MAX_PATH_LEN] = "";

/* Open the image, read the boot sector, and start at the root directory.
 * Returns 0 on success, -1 on failure. */
int mount_image(const char *path)
{
    img_fp = fopen(path, "r+");
    if (img_fp == NULL)
    {
        fprintf(stderr, "Error: image file '%s' does not exist or cannot be opened\n", path);
        return -1;
    }

    if (fread(&bpb, sizeof(BPB), 1, img_fp) != 1)
    {
        fprintf(stderr, "Error: could not read boot sector of '%s'\n", path);
        fclose(img_fp);
        img_fp = NULL;
        return -1;
    }

    /* Prompt shows only the file name, not the full path */
    const char *base = strrchr(path, '/');
    base = (base != NULL) ? base + 1 : path;
    strncpy(img_name, base, sizeof(img_name) - 1);
    img_name[sizeof(img_name) - 1] = '\0';

    cwd_cluster = bpb.BPB_RootClus;
    cwd_path[0] = '\0';
    return 0;
}

/* Close the image file */
void unmount_image(void)
{
    if (img_fp != NULL)
    {
        fclose(img_fp);
        img_fp = NULL;
    }
}

/* Sector where the data region begins (RootDirSectors is 0 on FAT32) */
uint32_t first_data_sector(void)
{
    return bpb.BPB_RsvdSecCnt + (bpb.BPB_NumFATs * bpb.BPB_FATSz32);
}