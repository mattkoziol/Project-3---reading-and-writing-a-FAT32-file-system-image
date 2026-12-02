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

/* ---------- Write helpers (used by create / update / delete) ---------- */

#define FSI_LEAD_SIG 0x41615252
#define FSI_STRUC_SIG 0x61417272
#define FSI_UNKNOWN 0xFFFFFFFF

/* Total number of data clusters; valid cluster numbers are 2..count+1 */
static uint32_t data_cluster_count(void)
{
    return (bpb.BPB_TotSec32 - first_data_sector()) / bpb.BPB_SecPerClus;
}

/* Write value into the FAT entry for cluster N in every copy of the FAT.
 * The top 4 bits of an existing entry are reserved and are preserved. */
void set_fat_entry(uint32_t cluster, uint32_t value)
{
    long saved_pos = ftell(img_fp);

    for (uint32_t fat = 0; fat < bpb.BPB_NumFATs; fat++)
    {
        long fat_sector = (long)bpb.BPB_RsvdSecCnt + (long)fat * bpb.BPB_FATSz32;
        long fat_offset = fat_sector * bpb.BPB_BytsPerSec + (long)cluster * 4;
        uint32_t old = 0;

        fseek(img_fp, fat_offset, SEEK_SET);
        if (fread(&old, sizeof(old), 1, img_fp) != 1)
            old = 0;

        uint32_t new_val = (old & ~FAT_ENTRY_MASK) | (value & FAT_ENTRY_MASK);
        fseek(img_fp, fat_offset, SEEK_SET);
        fwrite(&new_val, sizeof(new_val), 1, img_fp);
    }
    fflush(img_fp);
    fseek(img_fp, saved_pos, SEEK_SET);
}

/* Adjust the FSInfo free-cluster count by delta and record a next-free hint.
 * Does nothing if the FSInfo sector is missing or its signatures are wrong. */
static void update_fsinfo(int32_t delta, uint32_t next_free_hint)
{
    if (bpb.BPB_FSInfo == 0 || bpb.BPB_FSInfo == 0xFFFF)
        return;

    long base = (long)bpb.BPB_FSInfo * bpb.BPB_BytsPerSec;
    uint32_t lead_sig = 0, struc_sig = 0, free_count = 0;

    fseek(img_fp, base, SEEK_SET);
    if (fread(&lead_sig, 4, 1, img_fp) != 1 || lead_sig != FSI_LEAD_SIG)
        return;
    fseek(img_fp, base + 484, SEEK_SET);
    if (fread(&struc_sig, 4, 1, img_fp) != 1 || struc_sig != FSI_STRUC_SIG)
        return;
    if (fread(&free_count, 4, 1, img_fp) != 1)
        return;

    if (free_count != FSI_UNKNOWN)
    {
        free_count += delta;
        fseek(img_fp, base + 488, SEEK_SET);
        fwrite(&free_count, 4, 1, img_fp);
    }
    fseek(img_fp, base + 492, SEEK_SET);
    fwrite(&next_free_hint, 4, 1, img_fp);
    fflush(img_fp);
}

/* Find a free cluster, mark it end-of-chain in the FAT, and zero its
 * contents. Returns the cluster number, or 0 if the disk is full. */
uint32_t allocate_cluster(void)
{
    uint32_t last = data_cluster_count() + 1;
    long saved_pos = ftell(img_fp);

    for (uint32_t cluster = 2; cluster <= last; cluster++)
    {
        if (get_next_cluster(cluster) != 0)
            continue;

        set_fat_entry(cluster, FAT_EOC);

        /* Zero the cluster so stale data never looks like directory entries */
        uint32_t size = cluster_size();
        uint8_t zero[512] = {0};
        fseek(img_fp, cluster_to_offset(cluster), SEEK_SET);
        for (uint32_t written = 0; written < size; written += sizeof(zero))
        {
            uint32_t chunk = size - written < sizeof(zero) ? size - written : sizeof(zero);
            fwrite(zero, 1, chunk, img_fp);
        }
        fflush(img_fp);

        update_fsinfo(-1, cluster + 1 <= last ? cluster + 1 : 2);
        fseek(img_fp, saved_pos, SEEK_SET);
        return cluster;
    }

    fseek(img_fp, saved_pos, SEEK_SET);
    return 0;
}

/* Mark every cluster in the chain starting at first_cluster free in the FAT
 * and add them back to the FSInfo free count. A first cluster of 0 (an empty
 * file) is a no-op. */
void free_chain(uint32_t first_cluster)
{
    uint32_t last = data_cluster_count() + 1;
    int32_t freed = 0;

    for (uint32_t cluster = first_cluster; !is_end_of_chain(cluster) && cluster <= last;)
    {
        uint32_t next = get_next_cluster(cluster);
        set_fat_entry(cluster, 0);
        freed++;
        cluster = next;
    }
    if (freed > 0)
        update_fsinfo(freed, first_cluster);
}

/* Return the byte offset of an unused 32-byte slot in the directory that
 * starts at dir_cluster. If every cluster is full, a new cluster is linked
 * onto the end of the chain. Returns -1 if the disk is full. */
long find_free_entry_slot(uint32_t dir_cluster)
{
    uint32_t entries_per_cluster = cluster_size() / sizeof(DirEntry);
    uint32_t cluster = dir_cluster;
    uint32_t last_cluster = dir_cluster;
    DirEntry entry;

    while (!is_end_of_chain(cluster))
    {
        long base = cluster_to_offset(cluster);

        for (uint32_t i = 0; i < entries_per_cluster; i++)
        {
            long offset = base + (long)i * sizeof(DirEntry);
            fseek(img_fp, offset, SEEK_SET);
            if (fread(&entry, sizeof(DirEntry), 1, img_fp) != 1)
                return -1;

            if (entry.DIR_Name[0] == DIR_ENTRY_END || entry.DIR_Name[0] == DIR_ENTRY_FREE)
                return offset;
        }
        last_cluster = cluster;
        cluster = get_next_cluster(cluster);
    }

    /* Directory is full: grow it by one (zeroed) cluster */
    uint32_t new_cluster = allocate_cluster();
    if (new_cluster == 0)
        return -1;
    set_fat_entry(last_cluster, new_cluster);
    return cluster_to_offset(new_cluster);
}

/* Write a directory entry at the given byte offset in the image */
int write_entry(long offset, const DirEntry *entry)
{
    fseek(img_fp, offset, SEEK_SET);
    if (fwrite(entry, sizeof(DirEntry), 1, img_fp) != 1)
        return -1;
    fflush(img_fp);
    return 0;
}

/* Mark the directory entry at entry_offset (inside the directory starting
 * at dir_cluster) as deleted, together with any long-name entries that
 * sit directly in front of it and would otherwise be left orphaned. */
void delete_entry(uint32_t dir_cluster, long entry_offset)
{
    uint32_t entries_per_cluster = cluster_size() / sizeof(DirEntry);
    long doomed[21]; /* a long name uses at most 20 entries, plus the entry */
    int count = 0;
    DirEntry entry;

    for (uint32_t cluster = dir_cluster; !is_end_of_chain(cluster);
         cluster = get_next_cluster(cluster))
    {
        for (uint32_t i = 0; i < entries_per_cluster; i++)
        {
            long offset = cluster_to_offset(cluster) + (long)i * sizeof(DirEntry);
            fseek(img_fp, offset, SEEK_SET);
            if (fread(&entry, sizeof(DirEntry), 1, img_fp) != 1)
                return;

            int is_long_name = entry.DIR_Name[0] != DIR_ENTRY_FREE &&
                               (entry.DIR_Attr & ATTR_LONG_NAME) == ATTR_LONG_NAME;
            if (offset != entry_offset && !is_long_name)
            {
                count = 0; /* a different file: forget its long-name run */
                continue;
            }
            if (count < 21)
                doomed[count++] = offset;
            if (offset != entry_offset)
                continue;

            for (int j = 0; j < count; j++)
            {
                fseek(img_fp, doomed[j], SEEK_SET);
                fputc(DIR_ENTRY_FREE, img_fp);
            }
            fflush(img_fp);
            return;
        }
    }
}

/* Read (writing == 0) or write n bytes at byte position pos of the file
 * whose cluster chain starts at first_cluster, crossing cluster boundaries
 * as needed. The chain must already be long enough to cover pos + n. */
void chain_io(uint32_t first_cluster, uint32_t pos, uint8_t *buf, uint32_t n, int writing)
{
    uint32_t size = cluster_size();
    uint32_t cluster = first_cluster;
    uint32_t in_cluster = pos % size; /* position inside the current cluster */

    for (uint32_t skip = pos / size; skip > 0; skip--)
        cluster = get_next_cluster(cluster);

    while (n > 0 && !is_end_of_chain(cluster))
    {
        uint32_t chunk = n < size - in_cluster ? n : size - in_cluster;

        fseek(img_fp, cluster_to_offset(cluster) + in_cluster, SEEK_SET);
        if (writing)
            fwrite(buf, 1, chunk, img_fp);
        else if (fread(buf, 1, chunk, img_fp) != chunk)
            return;

        buf += chunk;
        n -= chunk;
        in_cluster = 0;
        cluster = get_next_cluster(cluster);
    }
    if (writing)
        fflush(img_fp);
}
