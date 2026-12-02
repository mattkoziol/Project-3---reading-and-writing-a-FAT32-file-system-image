#pragma once
#include <stdio.h>
#include <stdint.h>

/* Boot sector / BIOS Parameter Block (first 90 bytes of the image) */
typedef struct __attribute__((packed))
{
    uint8_t BS_jmpBoot[3];
    uint8_t BS_OEMName[8];
    uint16_t BPB_BytsPerSec;
    uint8_t BPB_SecPerClus;
    uint16_t BPB_RsvdSecCnt;
    uint8_t BPB_NumFATs;
    uint16_t BPB_RootEntCnt;
    uint16_t BPB_TotSec16;
    uint8_t BPB_Media;
    uint16_t BPB_FATSz16;
    uint16_t BPB_SecPerTrk;
    uint16_t BPB_NumHeads;
    uint32_t BPB_HiddSec;
    uint32_t BPB_TotSec32;
    /* FAT32 extended BPB */
    uint32_t BPB_FATSz32;
    uint16_t BPB_ExtFlags;
    uint16_t BPB_FSVer;
    uint32_t BPB_RootClus;
    uint16_t BPB_FSInfo;
    uint16_t BPB_BkBootSec;
    uint8_t BPB_Reserved[12];
    uint8_t BS_DrvNum;
    uint8_t BS_Reserved1;
    uint8_t BS_BootSig;
    uint32_t BS_VolID;
    uint8_t BS_VolLab[11];
    uint8_t BS_FilSysType[8];
} BPB;

/* 32-byte short-name directory entry */
typedef struct __attribute__((packed))
{
    uint8_t DIR_Name[11];
    uint8_t DIR_Attr;
    uint8_t DIR_NTRes;
    uint8_t DIR_CrtTimeTenth;
    uint16_t DIR_CrtTime;
    uint16_t DIR_CrtDate;
    uint16_t DIR_LstAccDate;
    uint16_t DIR_FstClusHI;
    uint16_t DIR_WrtTime;
    uint16_t DIR_WrtDate;
    uint16_t DIR_FstClusLO;
    uint32_t DIR_FileSize;
} DirEntry;

/* DIR_Attr values */
#define ATTR_READ_ONLY 0x01
#define ATTR_HIDDEN 0x02
#define ATTR_SYSTEM 0x04
#define ATTR_VOLUME_ID 0x08
#define ATTR_DIRECTORY 0x10
#define ATTR_ARCHIVE 0x20
#define ATTR_LONG_NAME 0x0F

#define DIR_ENTRY_FREE 0xE5       /* DIR_Name[0]: entry was deleted */
#define DIR_ENTRY_END 0x00        /* DIR_Name[0]: no more entries after this */
#define FAT_EOC_MIN 0x0FFFFFF8    /* FAT value >= this means end of chain */
#define FAT_ENTRY_MASK 0x0FFFFFFF /* FAT32 only uses the low 28 bits */
#define FAT_EOC 0x0FFFFFFF        /* value written to mark end of chain */
#define MAX_PATH_LEN 512

/* Shared state of the mounted image */
extern FILE *img_fp;
extern BPB bpb;
extern char img_name[256];
extern uint32_t cwd_cluster;        /* first cluster of current directory */
extern char cwd_path[MAX_PATH_LEN]; /* "" at root, "RED/" inside RED, etc. */

/* Mounting (fat32.c) */
int mount_image(const char *path);
void unmount_image(void);

/* Accessor helpers (fat32.c) */
uint32_t first_data_sector(void);
uint32_t cluster_size(void);
long cluster_to_offset(uint32_t cluster);
uint32_t get_next_cluster(uint32_t cluster);
int is_end_of_chain(uint32_t cluster);
uint32_t entry_first_cluster(const DirEntry *entry);
void entry_name_to_str(const DirEntry *entry, char *out);
long find_entry(uint32_t dir_cluster, const char *name, DirEntry *out);

/* Write helpers (fat32.c) */
void set_fat_entry(uint32_t cluster, uint32_t value);
uint32_t allocate_cluster(void);
long find_free_entry_slot(uint32_t dir_cluster);
int write_entry(long offset, const DirEntry *entry);

/* Commands */
void cmd_info(void);              /* info.c */
void cmd_ls(void);                /* navigation.c */
void cmd_cd(const char *dirname); /* navigation.c */
void cmd_mkdir(const char *dirname);  /* create.c */
void cmd_creat(const char *filename); /* create.c */