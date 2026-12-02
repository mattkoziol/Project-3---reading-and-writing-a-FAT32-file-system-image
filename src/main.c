#include "fat32.h"
#include "lexer.h"
#include <string.h>

/* Print an error if the command got the wrong number of arguments */
static int check_args(tokenlist *tokens, size_t expected)
{
    if (tokens->size != expected)
    {
        printf("Error: '%s' expects %zu argument(s)\n", tokens->items[0], expected - 1);
        return 0;
    }
    return 1;
}

/* Run one command. Returns 1 if the shell should exit. */
static int run_command(tokenlist *tokens)
{
    const char *cmd = tokens->items[0];

    if (strcmp(cmd, "exit") == 0)
    {
        if (check_args(tokens, 1))
            return 1;
    }
    else if (strcmp(cmd, "info") == 0)
    {
        if (check_args(tokens, 1))
            cmd_info();
    }
    else if (strcmp(cmd, "ls") == 0)
    {
        if (check_args(tokens, 1))
            cmd_ls();
    }
    else if (strcmp(cmd, "cd") == 0)
    {
        if (check_args(tokens, 2))
            cmd_cd(tokens->items[1]);
    }
    else if (strcmp(cmd, "mkdir") == 0)
    {
        if (check_args(tokens, 2))
            cmd_mkdir(tokens->items[1]);
    }
    else if (strcmp(cmd, "creat") == 0)
    {
        if (check_args(tokens, 2))
            cmd_creat(tokens->items[1]);
    }
    else if (strcmp(cmd, "open") == 0)
    {
        if (check_args(tokens, 3))
            cmd_open(tokens->items[1], tokens->items[2]);
    }
    else if (strcmp(cmd, "close") == 0)
    {
        if (check_args(tokens, 2))
            cmd_close(tokens->items[1]);
    }
    else if (strcmp(cmd, "lsof") == 0)
    {
        if (check_args(tokens, 1))
            cmd_lsof();
    }
    else if (strcmp(cmd, "lseek") == 0)
    {
        if (check_args(tokens, 3))
            cmd_lseek(tokens->items[1], tokens->items[2]);
    }
    else if (strcmp(cmd, "read") == 0)
    {
        if (check_args(tokens, 3))
            cmd_read(tokens->items[1], tokens->items[2]);
    }
    else if (strcmp(cmd, "write") == 0)
    {
        if (check_args(tokens, 3))
            cmd_write(tokens->items[1], tokens->items[2]);
    }
    else if (strcmp(cmd, "mv") == 0)
    {
        if (check_args(tokens, 3))
            cmd_mv(tokens->items[1], tokens->items[2]);
    }
    else if (strcmp(cmd, "rm") == 0)
    {
        if (tokens->size == 3 && strcmp(tokens->items[1], "-r") == 0)
            cmd_rm_recursive(tokens->items[2]);
        else if (check_args(tokens, 2))
            cmd_rm(tokens->items[1]);
    }
    else if (strcmp(cmd, "rmdir") == 0)
    {
        if (check_args(tokens, 2))
            cmd_rmdir(tokens->items[1]);
    }
    else
    {
        printf("Error: unknown command '%s'\n", cmd);
    }
    return 0;
}

int main(int argc, char *argv[])
{
    if (argc != 2)
    {
        fprintf(stderr, "Usage: %s [FAT32 image]\n", argv[0]);
        return 1;
    }
    if (mount_image(argv[1]) != 0)
        return 1;

    int done = 0;
    while (!done)
    {
        printf("%s/%s> ", img_name, cwd_path);
        fflush(stdout);

        char *input = get_input();
        if (feof(stdin) && input[0] == '\0')
        { /* Ctrl-D: treat as exit */
            free(input);
            printf("\n");
            break;
        }

        tokenlist *tokens = get_tokens(input);
        if (tokens->size > 0)
            done = run_command(tokens);

        free(input);
        free_tokens(tokens);
    }

    unmount_image();
    return 0;
}