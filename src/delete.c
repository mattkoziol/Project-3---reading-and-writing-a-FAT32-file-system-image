#include "fat32.h"
#include <string.h>

/* Return 1 if the directory starting at dir_cluster holds nothing but its
 * "." and ".." entries. Deleted entries and long-name pieces don't count. */
static int dir_is_empty(uint32_t dir_cluster)
{
    uint32_t entries_per_cluster = cluster_size() / sizeof(DirEntry);
    DirEntry entry;

    for (uint32_t cluster = dir_cluster; !is_end_of_chain(cluster);
         cluster = get_next_cluster(cluster))
    {
        for (uint32_t i = 0; i < entries_per_cluster; i++)
        {
            fseek(img_fp, cluster_to_offset(cluster) + (long)i * sizeof(DirEntry), SEEK_SET);
            if (fread(&entry, sizeof(DirEntry), 1, img_fp) != 1)
                return 1;

            if (entry.DIR_Name[0] == DIR_ENTRY_END)
                return 1; /* nothing after this */
            if (entry.DIR_Name[0] == DIR_ENTRY_FREE)
                continue;
            if ((entry.DIR_Attr & ATTR_LONG_NAME) == ATTR_LONG_NAME)
                continue;
            if (entry.DIR_Attr & ATTR_VOLUME_ID)
                continue;
            if (entry.DIR_Name[0] == '.')
                continue; /* "." and ".." (8.3 names can't otherwise start with '.') */
            return 0;
        }
    }
    return 1;
}

/* rm FILENAME: delete a file in the cwd and free its clusters */
void cmd_rm(const char *filename)
{
    DirEntry entry;
    long entry_offset = find_entry(cwd_cluster, filename, &entry);

    if (entry_offset == -1)
    {
        printf("Error: '%s' does not exist\n", filename);
        return;
    }
    if (entry.DIR_Attr & ATTR_DIRECTORY)
    {
        printf("Error: '%s' is a directory (use rmdir)\n", filename);
        return;
    }
    if (find_open_file(entry_offset) != NULL)
    {
        printf("Error: '%s' is open; close it first\n", filename);
        return;
    }

    /* remove the entry first so a crash mid-way leaks clusters rather than
     * leaving an entry pointing at freed ones */
    delete_entry(cwd_cluster, entry_offset);
    free_chain(entry_first_cluster(&entry));
}

/* rmdir DIRNAME: delete an empty directory in the cwd */
void cmd_rmdir(const char *dirname)
{
    DirEntry entry;

    if (strcmp(dirname, ".") == 0 || strcmp(dirname, "..") == 0)
    {
        printf("Error: '%s' cannot be removed\n", dirname);
        return;
    }

    long entry_offset = find_entry(cwd_cluster, dirname, &entry);
    if (entry_offset == -1)
    {
        printf("Error: '%s' does not exist\n", dirname);
        return;
    }
    if (!(entry.DIR_Attr & ATTR_DIRECTORY))
    {
        printf("Error: '%s' is not a directory\n", dirname);
        return;
    }

    uint32_t dir_cluster = entry_first_cluster(&entry);
    if (dir_has_open_files(dir_cluster))
    {
        printf("Error: '%s' contains open files\n", dirname);
        return;
    }
    if (!dir_is_empty(dir_cluster))
    {
        printf("Error: '%s' is not empty\n", dirname);
        return;
    }

    delete_entry(cwd_cluster, entry_offset);
    free_chain(dir_cluster);
}

/* ---------- Extra credit: rm -r ---------- */

/* Deepest nesting rm -r will follow; guards against a corrupt image whose
 * directories form a loop */
#define MAX_TREE_DEPTH 64

/* Call visit(child_entry, arg) for every real entry in the directory at
 * dir_cluster, skipping ".", "..", deleted, long-name and volume entries.
 * Stops early and returns visit's result if it returns non-zero. */
static int for_each_child(uint32_t dir_cluster, int (*visit)(const DirEntry *, int), int arg)
{
    uint32_t entries_per_cluster = cluster_size() / sizeof(DirEntry);
    DirEntry entry;

    for (uint32_t cluster = dir_cluster; !is_end_of_chain(cluster);
         cluster = get_next_cluster(cluster))
    {
        for (uint32_t i = 0; i < entries_per_cluster; i++)
        {
            fseek(img_fp, cluster_to_offset(cluster) + (long)i * sizeof(DirEntry), SEEK_SET);
            if (fread(&entry, sizeof(DirEntry), 1, img_fp) != 1)
                return 0;

            if (entry.DIR_Name[0] == DIR_ENTRY_END)
                return 0;
            if (entry.DIR_Name[0] == DIR_ENTRY_FREE ||
                (entry.DIR_Attr & ATTR_LONG_NAME) == ATTR_LONG_NAME ||
                (entry.DIR_Attr & ATTR_VOLUME_ID) || entry.DIR_Name[0] == '.')
                continue;

            int result = visit(&entry, arg);
            if (result != 0)
                return result;
        }
    }
    return 0;
}

/* Returns 1 if a file is open anywhere under this entry's subtree,
 * 2 if the tree is nested too deeply, 0 otherwise */
static int check_subtree(const DirEntry *entry, int depth)
{
    if (!(entry->DIR_Attr & ATTR_DIRECTORY))
        return 0;
    if (depth > MAX_TREE_DEPTH)
        return 2;

    uint32_t dir_cluster = entry_first_cluster(entry);
    if (dir_has_open_files(dir_cluster))
        return 1;
    return for_each_child(dir_cluster, check_subtree, depth + 1);
}

/* Free every cluster under this entry, children first. The entries inside
 * removed directories are not cleared: their clusters are freed, and
 * allocate_cluster zeroes a cluster before reusing it. */
static int free_subtree(const DirEntry *entry, int depth)
{
    uint32_t first_cluster = entry_first_cluster(entry);

    if (entry->DIR_Attr & ATTR_DIRECTORY)
        for_each_child(first_cluster, free_subtree, depth + 1);
    free_chain(first_cluster);
    return 0;
}

/* rm -r NAME: delete a file, or a directory and everything inside it */
void cmd_rm_recursive(const char *name)
{
    DirEntry entry;

    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
    {
        printf("Error: '%s' cannot be removed\n", name);
        return;
    }

    long entry_offset = find_entry(cwd_cluster, name, &entry);
    if (entry_offset == -1)
    {
        printf("Error: '%s' does not exist\n", name);
        return;
    }
    if (!(entry.DIR_Attr & ATTR_DIRECTORY))
    {
        cmd_rm(name);
        return;
    }

    /* check the whole tree before changing anything */
    int problem = check_subtree(&entry, 0);
    if (problem == 1)
    {
        printf("Error: '%s' contains open files; close them first\n", name);
        return;
    }
    if (problem == 2)
    {
        printf("Error: '%s' is nested more than %d levels deep\n", name, MAX_TREE_DEPTH);
        return;
    }

    delete_entry(cwd_cluster, entry_offset);
    free_subtree(&entry, 0);
}
