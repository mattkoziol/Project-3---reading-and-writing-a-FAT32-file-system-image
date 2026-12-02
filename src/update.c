#include "fat32.h"
#include <string.h>

/* Make the file's cluster chain at least `needed` clusters long, giving an
 * empty file its first cluster. Updates entry's first-cluster fields in
 * memory only. Returns 0 on success, -1 if the disk is full. */
static int extend_chain(DirEntry *entry, uint32_t needed)
{
    uint32_t last = entry_first_cluster(entry);
    uint32_t have = 1;

    if (last == 0)
    {
        last = allocate_cluster();
        if (last == 0)
            return -1;
        entry->DIR_FstClusHI = (uint16_t)(last >> 16);
        entry->DIR_FstClusLO = (uint16_t)(last & 0xFFFF);
    }

    /* walk to the last cluster of the chain, counting as we go */
    for (uint32_t next = get_next_cluster(last); !is_end_of_chain(next);
         next = get_next_cluster(last))
    {
        last = next;
        have++;
    }

    for (; have < needed; have++)
    {
        uint32_t new_cluster = allocate_cluster(); /* already marked EOC */
        if (new_cluster == 0)
            return -1;
        set_fat_entry(last, new_cluster);
        last = new_cluster;
    }
    return 0;
}

/* write FILENAME "STRING": overwrite the file with STRING starting at its
 * offset, growing the file if needed, and advance the offset past it */
void cmd_write(const char *filename, const char *string)
{
    DirEntry entry;
    OpenFile *file = lookup_open_file(filename, &entry);

    if (file == NULL)
        return;
    if (strchr(file->mode, 'w') == NULL)
    {
        printf("Error: '%s' is not opened for writing\n", filename);
        return;
    }

    uint32_t length = (uint32_t)strlen(string);
    if (length == 0)
        return;

    uint32_t end = file->offset + length;
    uint32_t needed = (end + cluster_size() - 1) / cluster_size();
    int grown = extend_chain(&entry, needed);

    if (grown == 0)
    {
        chain_io(entry_first_cluster(&entry), file->offset, (uint8_t *)string, length, 1);
        if (end > entry.DIR_FileSize)
            entry.DIR_FileSize = end;
        file->offset = end;
    }
    else
    {
        printf("Error: no space left to write to '%s'\n", filename);
    }
    write_entry(file->entry_offset, &entry); /* records size and first cluster */
}

/* Point the ".." entry of the directory at dir_cluster to a new parent */
static void set_parent(uint32_t dir_cluster, uint32_t parent_cluster)
{
    long offset = cluster_to_offset(dir_cluster) + sizeof(DirEntry); /* 2nd entry */
    DirEntry dotdot;

    /* ".." stores cluster 0 when the parent is the root directory */
    if (parent_cluster == bpb.BPB_RootClus)
        parent_cluster = 0;

    fseek(img_fp, offset, SEEK_SET);
    if (fread(&dotdot, sizeof(DirEntry), 1, img_fp) != 1)
        return;
    dotdot.DIR_FstClusHI = (uint16_t)(parent_cluster >> 16);
    dotdot.DIR_FstClusLO = (uint16_t)(parent_cluster & 0xFFFF);
    write_entry(offset, &dotdot);
}

/* mv SRC DEST: if DEST is a directory in the cwd, move SRC into it;
 * if DEST does not exist, rename SRC to DEST */
void cmd_mv(const char *src, const char *dest)
{
    DirEntry entry, dest_entry;
    char name[13];

    long src_offset = find_entry(cwd_cluster, src, &entry);
    if (src_offset == -1)
    {
        printf("Error: '%s' does not exist\n", src);
        return;
    }
    if (strcmp(src, ".") == 0 || strcmp(src, "..") == 0)
    {
        printf("Error: '%s' cannot be moved\n", src);
        return;
    }

    int is_dir = entry.DIR_Attr & ATTR_DIRECTORY;
    uint32_t src_cluster = entry_first_cluster(&entry);
    if (find_open_file(src_offset) != NULL || (is_dir && dir_has_open_files(src_cluster)))
    {
        printf("Error: '%s' must be closed before it can be moved\n", src);
        return;
    }

    long dest_offset = find_entry(cwd_cluster, dest, &dest_entry);
    if (dest_offset == -1)
    {
        /* DEST is a new name: rewrite the entry in place under that name
         * (deleting first also clears the old long-name entries) */
        if (str_to_short_name(dest, entry.DIR_Name) != 0)
        {
            printf("Error: '%s' is not a valid FAT32 short name (8.3 format)\n", dest);
            return;
        }
        delete_entry(cwd_cluster, src_offset);
        write_entry(src_offset, &entry);
        return;
    }
    if (!(dest_entry.DIR_Attr & ATTR_DIRECTORY))
    {
        printf("Error: '%s' is an existing file, not a directory\n", dest);
        return;
    }
    if (dest_offset == src_offset)
    {
        printf("Error: cannot move '%s' into itself\n", src);
        return;
    }

    /* DEST is a directory (".." of a first-level directory stores 0 = root) */
    uint32_t dest_cluster = entry_first_cluster(&dest_entry);
    if (dest_cluster == 0)
        dest_cluster = bpb.BPB_RootClus;

    entry_name_to_str(&entry, name);
    if (find_entry(dest_cluster, name, NULL) != -1)
    {
        printf("Error: '%s' already exists in '%s'\n", name, dest);
        return;
    }

    long slot = find_free_entry_slot(dest_cluster);
    if (slot == -1 || write_entry(slot, &entry) != 0)
    {
        printf("Error: no space left to move '%s'\n", src);
        return;
    }

    delete_entry(cwd_cluster, src_offset); /* remove the old entry */
    if (is_dir)
        set_parent(src_cluster, dest_cluster);
}
