#include "fat32.h"
#include <string.h>

/* ls: print every short-name entry in the current directory, following
 * the directory's whole cluster chain */
void cmd_ls(void)
{
    uint32_t entries_per_cluster = cluster_size() / sizeof(DirEntry);
    uint32_t cluster = cwd_cluster;
    DirEntry entry;
    char name[13];

    while (!is_end_of_chain(cluster))
    {
        fseek(img_fp, cluster_to_offset(cluster), SEEK_SET);

        for (uint32_t i = 0; i < entries_per_cluster; i++)
        {
            if (fread(&entry, sizeof(DirEntry), 1, img_fp) != 1)
                return;

            if (entry.DIR_Name[0] == DIR_ENTRY_END)
                return;
            if (entry.DIR_Name[0] == DIR_ENTRY_FREE)
                continue;
            if ((entry.DIR_Attr & ATTR_LONG_NAME) == ATTR_LONG_NAME)
                continue;
            if (entry.DIR_Attr & ATTR_VOLUME_ID)
                continue;

            entry_name_to_str(&entry, name);
            printf("%s\n", name);
        }
        cluster = get_next_cluster(cluster);
    }
}

/* Drop the last directory from cwd_path ("RED/BLUE/" -> "RED/") */
static void path_go_up(void)
{
    size_t len = strlen(cwd_path);
    if (len == 0)
        return;

    cwd_path[len - 1] = '\0'; /* remove trailing '/' */
    char *last_slash = strrchr(cwd_path, '/');
    if (last_slash != NULL)
        *(last_slash + 1) = '\0';
    else
        cwd_path[0] = '\0'; /* back at root */
}

/* cd DIRNAME: change the current working directory */
void cmd_cd(const char *dirname)
{
    DirEntry entry;

    if (find_entry(cwd_cluster, dirname, &entry) == -1)
    {
        printf("Error: '%s' does not exist\n", dirname);
        return;
    }
    if (!(entry.DIR_Attr & ATTR_DIRECTORY))
    {
        printf("Error: '%s' is not a directory\n", dirname);
        return;
    }

    if (strcmp(dirname, ".") == 0)
        return;

    /* ".." that points at the root stores cluster 0, so map it to the root */
    uint32_t target = entry_first_cluster(&entry);
    if (target == 0)
        target = bpb.BPB_RootClus;
    cwd_cluster = target;

    if (strcmp(dirname, "..") == 0)
    {
        path_go_up();
    }
    else
    {
        char name[13];
        entry_name_to_str(&entry, name);
        if (strlen(cwd_path) + strlen(name) + 2 < MAX_PATH_LEN)
        {
            strcat(cwd_path, name);
            strcat(cwd_path, "/");
        }
    }
}