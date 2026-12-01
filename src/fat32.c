#include "fat32.h"
#include <string.h>
#include <ctype.h>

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

/* Number of bytes in one cluster */
uint32_t cluster_size(void)
{
    return bpb.BPB_BytsPerSec * bpb.BPB_SecPerClus;
}

/* Byte offset in the image where cluster N starts */
long cluster_to_offset(uint32_t cluster)
{
    long sector = ((long)(cluster - 2) * bpb.BPB_SecPerClus) + first_data_sector();
    return sector * bpb.BPB_BytsPerSec;
}

/* Look up cluster N in the first FAT and return the next cluster in the chain */
uint32_t get_next_cluster(uint32_t cluster)
{
    long fat_offset = (long)bpb.BPB_RsvdSecCnt * bpb.BPB_BytsPerSec + (long)cluster * 4;
    uint32_t next = 0;
    long saved_pos = ftell(img_fp);

    fseek(img_fp, fat_offset, SEEK_SET);
    if (fread(&next, sizeof(next), 1, img_fp) != 1)
        next = FAT_EOC_MIN;
    fseek(img_fp, saved_pos, SEEK_SET);

    return next & FAT_ENTRY_MASK;
}

/* True if this cluster value marks the end of a chain (or is invalid) */
int is_end_of_chain(uint32_t cluster)
{
    return cluster >= FAT_EOC_MIN || cluster < 2;
}

/* First cluster of a file/dir = (hi word << 16) | lo word */
uint32_t entry_first_cluster(const DirEntry *entry)
{
    return ((uint32_t)entry->DIR_FstClusHI << 16) | entry->DIR_FstClusLO;
}

/* Convert the padded 11-byte DIR_Name into a normal C string ("RED", "FILE.TXT").
 * out must hold at least 13 chars. */
void entry_name_to_str(const DirEntry *entry, char *out)
{
    int len = 0;

    for (int i = 0; i < 8 && entry->DIR_Name[i] != ' '; i++)
        out[len++] = entry->DIR_Name[i];

    if (entry->DIR_Name[8] != ' ')
    {
        out[len++] = '.';
        for (int i = 8; i < 11 && entry->DIR_Name[i] != ' '; i++)
            out[len++] = entry->DIR_Name[i];
    }
    out[len] = '\0';
}

/* Case-insensitive string compare (strcasecmp is not in strict C99) */
static int names_equal(const char *a, const char *b)
{
    while (*a && *b)
    {
        if (toupper((unsigned char)*a) != toupper((unsigned char)*b))
            return 0;
        a++;
        b++;
    }
    return *a == *b;
}

/* Search every cluster of the directory starting at dir_cluster for a
 * short-name entry called name. If found, copies it into out (if not NULL)
 * and returns its byte offset in the image so callers can update it later.
 * Returns -1 if not found. */
long find_entry(uint32_t dir_cluster, const char *name, DirEntry *out)
{
    uint32_t entries_per_cluster = cluster_size() / sizeof(DirEntry);
    uint32_t cluster = dir_cluster;
    DirEntry entry;
    char entry_name[13];

    while (!is_end_of_chain(cluster))
    {
        long base = cluster_to_offset(cluster);

        for (uint32_t i = 0; i < entries_per_cluster; i++)
        {
            long offset = base + (long)i * sizeof(DirEntry);
            fseek(img_fp, offset, SEEK_SET);
            if (fread(&entry, sizeof(DirEntry), 1, img_fp) != 1)
                return -1;

            if (entry.DIR_Name[0] == DIR_ENTRY_END)
                return -1;
            if (entry.DIR_Name[0] == DIR_ENTRY_FREE)
                continue;
            if ((entry.DIR_Attr & ATTR_LONG_NAME) == ATTR_LONG_NAME)
                continue;

            entry_name_to_str(&entry, entry_name);
            if (names_equal(entry_name, name))
            {
                if (out != NULL)
                    *out = entry;
                return offset;
            }
        }
        cluster = get_next_cluster(cluster);
    }
    return -1;
}