## Division of labor:

Mehdi: Part 1 and Part 2
Matthew: Part 4 and Part 5
Samson: Part 3 and part 6

## File listing:

Project-3---reading-and-writing-a-FAT32-file-system-image/
│
├── src/
│ ├── main.c # Shell loop, argument check, command dispatch
│ ├── lexer.c # Input tokenizer (from Project 1)
│ ├── fat32.c # Mount/unmount, shared FAT32 helpers (cluster math,
│ │ # FAT lookup/allocation, directory entry search/write)
│ ├── info.c # info
│ ├── navigation.c # cd, ls
│ ├── create.c # mkdir, creat
│ ├── openfile.c # open, close, lsof, lseek, read
│ ├── update.c # write, mv
│ └── delete.c # rm, rmdir
│
├── include/
│ ├── fat32.h # BPB/directory entry structs, constants, shared prototypes
│ └── lexer.h # Tokenizer types and prototypes
│
├── .gitignore
├── Makefile # Builds bin/filesys
└── README.md

## Description of how to compile and run program:

### Requirements

- **Compiler**: `gcc` (C99)
- **Dependencies**: None (standard C library only)
- **Image**: a FAT32 image file (e.g. `fat32.img`)

### Compilation

From the project root:

```bash
make
```

This compiles each file in `src/` into `obj/` and links them into the executable `bin/filesys`.

To remove compiled files:

```bash
make clean
```

### Execution

```bash
./bin/filesys fat32.img
```

This mounts the given FAT32 image and opens a shell with the prompt `[IMAGE_NAME]/[PATH_IN_IMAGE]/>`
(e.g. `fat32.img/>` at the root, `fat32.img/RED/>` inside `RED`). Enter commands at the prompt;
type `exit` to close the image and quit.

Supported commands: `info`, `exit`, `ls`, `cd`, `mkdir`, `creat`, `open`, `close`, `lsof`,
`lseek`, `read`, `write`, `mv`, `rm`, `rmdir`.

## AI use:

Mehdi - I used Claude to help me complete my parts of the project: mounting the image, info, exit, ls, and cd. It walked me through the work step by step, gave me the code for each part, and explained how it connected to the FAT32 spec and the lecture slides. I added each step to the project myself, then compiled and tested it on the provided image to make sure it worked before moving on. When I ran into problems, like build errors, I worked through them with Claude's help until everything ran correctly.

Samson - I used Claude to help me complete my parts of the project during parts 3 and 6 covering the create and delete steps. It helped me to better understand the concepts, assist in my solution, and refactor my previous code. I compiled and tested each step on the provided image to make sure it worked and that I understood its functionality. I used Claude to create separate unit tests and also to help debug when errors occurred, 

Matthew - I used Claude to help me complete my parts of the project: Part 4 (open, close, lsof, lseek, read) and Part 5 (write, mv). It helped me write the code for each command and the shared helpers they needed (the open file table, following and extending cluster chains, and updating directory entries), and explained how each piece connected to the FAT32 spec and the lecture slides. I compiled and tested the commands on the provided image to make sure they worked, and worked through any errors with Claude's help until everything ran correctly.
