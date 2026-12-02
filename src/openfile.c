#include "fat32.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* The open-file table. Closed slots are zeroed and reused lowest-first. */
static OpenFile open_files[MAX_OPEN_FILES];

/* Return the table slot for the file whose directory entry is at
 * entry_offset, or NULL if that file is not open */
OpenFile *find_open_file(long entry_offset)
{
    for (int i = 0; i < MAX_OPEN_FILES; i++)
    {
        if (open_files[i].in_use && open_files[i].entry_offset == entry_offset)
            return &open_files[i];
    }
    return NULL;
}

/* Return 1 if any open file lives directly inside the given directory */
int dir_has_open_files(uint32_t dir_cluster)
{
    for (int i = 0; i < MAX_OPEN_FILES; i++)
    {
        if (open_files[i].in_use && open_files[i].dir_cluster == dir_cluster)
            return 1;
    }
    return 0;
}

/* Find an opened file by name in the current directory and load its
 * directory entry. Prints an error and returns NULL if the name does not
 * exist, is a directory, or is not open. */
OpenFile *lookup_open_file(const char *name, DirEntry *entry)
{
    long entry_offset = find_entry(cwd_cluster, name, entry);
    if (entry_offset == -1)
    {
        printf("Error: '%s' does not exist\n", name);
        return NULL;
    }
    if (entry->DIR_Attr & ATTR_DIRECTORY)
    {
        printf("Error: '%s' is a directory\n", name);
        return NULL;
    }

    OpenFile *file = find_open_file(entry_offset);
    if (file == NULL)
        printf("Error: '%s' is not open\n", name);
    return file;
}

/* Parse a non-negative decimal number. Returns 1 on success. */
static int parse_number(const char *text, uint32_t *out)
{
    char *end;

    if (!isdigit((unsigned char)text[0]))
        return 0;
    unsigned long value = strtoul(text, &end, 10);
    if (*end != '\0')
        return 0;

    *out = value > UINT32_MAX ? UINT32_MAX : (uint32_t)value;
    return 1;
}

/* open FILENAME FLAG: add a file in the cwd to the open-file table */
void cmd_open(const char *filename, const char *flag)
{
    if (strcmp(flag, "-r") != 0 && strcmp(flag, "-w") != 0 &&
        strcmp(flag, "-rw") != 0 && strcmp(flag, "-wr") != 0)
    {
        printf("Error: invalid mode '%s' (use -r, -w, -rw or -wr)\n", flag);
        return;
    }

    DirEntry entry;
    long entry_offset = find_entry(cwd_cluster, filename, &entry);
    if (entry_offset == -1)
    {
        printf("Error: '%s' does not exist\n", filename);
        return;
    }
    if (entry.DIR_Attr & ATTR_DIRECTORY)
    {
        printf("Error: '%s' is a directory\n", filename);
        return;
    }
    if (find_open_file(entry_offset) != NULL)
    {
        printf("Error: '%s' is already open\n", filename);
        return;
    }

    for (int i = 0; i < MAX_OPEN_FILES; i++)
    {
        OpenFile *file = &open_files[i];
        if (file->in_use)
            continue;

        file->in_use = 1;
        file->entry_offset = entry_offset;
        file->dir_cluster = cwd_cluster;
        file->offset = 0;
        strcpy(file->mode, flag + 1); /* drop the leading '-' */
        entry_name_to_str(&entry, file->name);
        snprintf(file->path, sizeof(file->path), "%s/%s", img_name, cwd_path);
        return;
    }
    printf("Error: at most %d files can be open at once\n", MAX_OPEN_FILES);
}

/* close FILENAME: remove a file in the cwd from the open-file table */
void cmd_close(const char *filename)
{
    DirEntry entry;
    OpenFile *file = lookup_open_file(filename, &entry);

    if (file != NULL)
        memset(file, 0, sizeof(*file));
}

/* lsof: list every opened file */
void cmd_lsof(void)
{
    int any_open = 0;

    for (int i = 0; i < MAX_OPEN_FILES; i++)
    {
        const OpenFile *file = &open_files[i];
        if (!file->in_use)
            continue;

        if (!any_open)
            printf("%-6s %-13s %-5s %-11s %s\n", "INDEX", "NAME", "MODE", "OFFSET", "PATH");
        any_open = 1;
        printf("%-6d %-13s %-5s %-11u %s\n", i, file->name, file->mode,
               (unsigned)file->offset, file->path);
    }
    if (!any_open)
        printf("No files are currently open\n");
}

/* lseek FILENAME OFFSET: set the position used by the next read/write */
void cmd_lseek(const char *filename, const char *offset)
{
    DirEntry entry;
    uint32_t new_offset;
    OpenFile *file = lookup_open_file(filename, &entry);

    if (file == NULL)
        return;
    if (!parse_number(offset, &new_offset))
    {
        printf("Error: '%s' is not a valid offset\n", offset);
        return;
    }
    if (new_offset > entry.DIR_FileSize)
    {
        printf("Error: offset %u is larger than the size of '%s' (%u bytes)\n",
               (unsigned)new_offset, filename, (unsigned)entry.DIR_FileSize);
        return;
    }
    file->offset = new_offset;
}

/* read FILENAME SIZE: print up to SIZE bytes starting at the file's offset,
 * stopping at the end of the file, and advance the offset past them */
void cmd_read(const char *filename, const char *size)
{
    DirEntry entry;
    uint32_t count;
    OpenFile *file = lookup_open_file(filename, &entry);

    if (file == NULL)
        return;
    if (strchr(file->mode, 'r') == NULL)
    {
        printf("Error: '%s' is not opened for reading\n", filename);
        return;
    }
    if (!parse_number(size, &count))
    {
        printf("Error: '%s' is not a valid size\n", size);
        return;
    }

    uint32_t remaining = entry.DIR_FileSize - file->offset;
    if (count > remaining)
        count = remaining;
    if (count == 0)
        return;

    uint8_t *data = malloc(count);
    if (data == NULL)
    {
        printf("Error: out of memory\n");
        return;
    }
    chain_io(entry_first_cluster(&entry), file->offset, data, count, 0);
    fwrite(data, 1, count, stdout);
    if (data[count - 1] != '\n') /* keep the next prompt on its own line */
        printf("\n");
    free(data);

    file->offset += count;
}
