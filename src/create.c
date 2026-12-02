#define _POSIX_C_SOURCE 200809L /* for localtime_r */
#include "fat32.h"
#include <string.h>
#include <ctype.h>
#include <time.h>

/* Characters that are not allowed anywhere in a short (8.3) name */
static int is_valid_name_char(char c)
{
    if ((unsigned char)c < 0x20 || (unsigned char)c > 0x7E)
        return 0;
    return strchr("\"*+,./:;<=>?[\\]| ", c) == NULL;
}

/* Convert "file.txt" into the padded 11-byte form "FILE    TXT".
 * Returns 0 on success, -1 if the name is not a valid 8.3 name. */
int str_to_short_name(const char *name, uint8_t out[11])
{
    memset(out, ' ', 11);

    if (name[0] == '\0' || strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
        return -1;

    const char *dot = strchr(name, '.');
    size_t base_len = dot ? (size_t)(dot - name) : strlen(name);
    size_t ext_len = dot ? strlen(dot + 1) : 0;

    if (base_len == 0 || base_len > 8 || ext_len > 3)
        return -1;
    if (dot && strchr(dot + 1, '.') != NULL) /* only one dot allowed */
        return -1;

    for (size_t i = 0; i < base_len; i++)
    {
        if (!is_valid_name_char(name[i]))
            return -1;
        out[i] = (uint8_t)toupper((unsigned char)name[i]);
    }
    for (size_t i = 0; i < ext_len; i++)
    {
        if (!is_valid_name_char(dot[1 + i]))
            return -1;
        out[8 + i] = (uint8_t)toupper((unsigned char)dot[1 + i]);
    }

    /* 0xE5 as the first byte means "deleted"; FAT stores it as 0x05 */
    if (out[0] == DIR_ENTRY_FREE)
        out[0] = 0x05;
    return 0;
}

/* Fill in the creation / write / access timestamps with the current time */
static void stamp_times(DirEntry *entry)
{
    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);

    uint16_t date = (uint16_t)(((tm_now.tm_year - 80) << 9) | ((tm_now.tm_mon + 1) << 5) |
                               tm_now.tm_mday);
    uint16_t tod = (uint16_t)((tm_now.tm_hour << 11) | (tm_now.tm_min << 5) | (tm_now.tm_sec / 2));

    entry->DIR_CrtTimeTenth = (uint8_t)((tm_now.tm_sec % 2) * 100);
    entry->DIR_CrtTime = tod;
    entry->DIR_CrtDate = date;
    entry->DIR_LstAccDate = date;
    entry->DIR_WrtTime = tod;
    entry->DIR_WrtDate = date;
}

/* Build a fresh directory entry */
static void build_entry(DirEntry *entry, const uint8_t name[11], uint8_t attr,
                        uint32_t first_cluster)
{
    memset(entry, 0, sizeof(*entry));
    memcpy(entry->DIR_Name, name, 11);
    entry->DIR_Attr = attr;
    entry->DIR_FstClusHI = (uint16_t)(first_cluster >> 16);
    entry->DIR_FstClusLO = (uint16_t)(first_cluster & 0xFFFF);
    entry->DIR_FileSize = 0;
    stamp_times(entry);
}

/* Shared checks for mkdir/creat. Returns 0 if name can be created. */
static int validate_new_name(const char *name, uint8_t short_name[11])
{
    if (str_to_short_name(name, short_name) != 0)
    {
        printf("Error: '%s' is not a valid FAT32 short name (8.3 format)\n", name);
        return -1;
    }

    DirEntry existing;
    if (find_entry(cwd_cluster, name, &existing) != -1)
    {
        if (existing.DIR_Attr & ATTR_DIRECTORY)
            printf("Error: a directory named '%s' already exists\n", name);
        else
            printf("Error: a file named '%s' already exists\n", name);
        return -1;
    }
    return 0;
}

/* mkdir DIRNAME: create a new directory (with "." and "..") in the cwd */
void cmd_mkdir(const char *dirname)
{
    uint8_t short_name[11];
    if (validate_new_name(dirname, short_name) != 0)
        return;

    /* Reserve the slot in the parent first, since it may grow the parent */
    long slot = find_free_entry_slot(cwd_cluster);
    if (slot == -1)
    {
        printf("Error: no space left to create '%s'\n", dirname);
        return;
    }

    uint32_t new_cluster = allocate_cluster(); /* already zeroed */
    if (new_cluster == 0)
    {
        printf("Error: no space left to create '%s'\n", dirname);
        return;
    }

    /* "." points at itself; ".." points at the parent (0 if parent is root) */
    DirEntry dot, dotdot;
    uint8_t dot_name[11], dotdot_name[11];
    memset(dot_name, ' ', 11);
    memset(dotdot_name, ' ', 11);
    dot_name[0] = '.';
    dotdot_name[0] = '.';
    dotdot_name[1] = '.';

    uint32_t parent = (cwd_cluster == bpb.BPB_RootClus) ? 0 : cwd_cluster;
    build_entry(&dot, dot_name, ATTR_DIRECTORY, new_cluster);
    build_entry(&dotdot, dotdot_name, ATTR_DIRECTORY, parent);

    long base = cluster_to_offset(new_cluster);
    write_entry(base, &dot);
    write_entry(base + sizeof(DirEntry), &dotdot);

    DirEntry entry;
    build_entry(&entry, short_name, ATTR_DIRECTORY, new_cluster);
    if (write_entry(slot, &entry) != 0)
        printf("Error: failed to write directory entry for '%s'\n", dirname);
}

/* creat FILENAME: create an empty (0-byte) file in the cwd */
void cmd_creat(const char *filename)
{
    uint8_t short_name[11];
    if (validate_new_name(filename, short_name) != 0)
        return;

    long slot = find_free_entry_slot(cwd_cluster);
    if (slot == -1)
    {
        printf("Error: no space left to create '%s'\n", filename);
        return;
    }

    /* An empty file has no clusters: first cluster 0, size 0 */
    DirEntry entry;
    build_entry(&entry, short_name, ATTR_ARCHIVE, 0);
    if (write_entry(slot, &entry) != 0)
        printf("Error: failed to write directory entry for '%s'\n", filename);
}
