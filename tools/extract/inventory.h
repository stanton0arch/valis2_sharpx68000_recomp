/*
 * Inventory of everything found on the disk images, and its reports.
 *
 * inventory.txt is meant to be read; inventory.tsv holds one tab-separated
 * line per item for other tools.
 */
#ifndef V2_TOOLS_EXTRACT_INVENTORY_H
#define V2_TOOLS_EXTRACT_INVENTORY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "base/compiler.h"
#include "base/fs.h"
#include "base/sha1.h"
#include "disk/disk_image.h"
#include "disk/human_fat.h"
#include "formats/human_exe.h"

enum {
    INV_PATH_CAPACITY = 320,
    INV_OUTPUT_CAPACITY = 384,
    INV_TEXT_CAPACITY = 192,
    INV_NOTE_CAPACITY = 128,
    INV_NO_DISK = -1
};

typedef enum inv_kind {
    INV_FILE, /* live file, written as stored */
    INV_DIRECTORY,
    INV_LABEL,    /* volume label */
    INV_DELETED,  /* deleted directory entry, recovered when possible */
    INV_UNPACKED, /* decoded content of a packed (.A68) file */
    INV_TEXT,     /* UTF-8 copy of a Shift-JIS text */
    INV_BOOT_SECTOR,
    INV_FREE_SPACE /* unallocated clusters, concatenated */
} inv_kind;

typedef struct inv_item {
    int disk; /* index in inventory.disks */
    inv_kind kind;
    char path[INV_PATH_CAPACITY];     /* location on the disk, UTF-8 */
    char output[INV_OUTPUT_CAPACITY]; /* written file, relative to the output directory; "" if none
                                       */
    uint64_t size;
    bool hashed;
    uint32_t crc32;
    char sha1[V2_SHA1_HEX_SIZE];
    bool has_entry; /* date, time and attributes come from a directory entry */
    uint16_t date;
    uint16_t time;
    uint8_t attributes;
    char content[INV_TEXT_CAPACITY]; /* what the data is */
    char note[INV_NOTE_CAPACITY];    /* decoding or recovery remarks */
    bool packed;
    uint32_t packed_size;
    bool program;
    v2_exe_info exe;
    bool text;
    size_t text_lines;
} inv_item;

typedef struct inv_disk {
    char image_path[V2_PATH_CAPACITY];
    unsigned number;       /* 1-based disk number */
    bool number_from_disk; /* read from DISKNO.TXT */
    char folder[16];       /* output folder: "disk1"... */
    bool readable;         /* image parsed and file system mounted */
    char error[INV_NOTE_CAPACITY];
    uint64_t file_size;
    uint32_t crc32;
    char sha1[V2_SHA1_HEX_SIZE];
    v2_image_container container;
    unsigned media_type;
    unsigned tracks_present;
    unsigned track_count;
    size_t trailing_bytes;
    size_t sector_count;
    unsigned sector_size;
    v2_fat_layout layout;
    v2_fat_layout_source layout_source;
    char boot_oem[20];
    v2_fat_stats stats;
    v2_fat_status scan_status;
    unsigned packed;
    unsigned packed_failed;
    unsigned programs;
    unsigned texts;
    unsigned recovered_full;
    unsigned recovered_partial;
    unsigned recovered_lost;
    unsigned files_written;
    uint64_t bytes_written;
} inv_disk;

typedef struct inventory {
    inv_disk *disks;
    size_t disk_count;
    inv_item *items;
    size_t item_count;
    size_t item_capacity;
    char (*warnings)[INV_TEXT_CAPACITY];
    size_t warning_count;
    size_t warning_capacity;
    char output_dir[V2_PATH_CAPACITY]; /* absolute; "" when only listing */
    char started[32];                  /* local time of the run */
} inventory;

bool inventory_init(inventory *inv, size_t disk_count);
void inventory_free(inventory *inv);
/* Appends a copy of item. */
bool inventory_push(inventory *inv, const inv_item *item);
/* Records a warning, also sent to the log. disk is an index or INV_NO_DISK. */
void inventory_warn(inventory *inv, int disk, const char *format, ...) V2_PRINTF_LIKE(3, 4);

void inv_item_init(inv_item *item, int disk, inv_kind kind);
void inv_item_hash(inv_item *item, const void *data, size_t size);

bool inventory_write_text(const inventory *inv, const char *path);
bool inventory_write_tsv(const inventory *inv, const char *path);
/* File and deleted entry tables, for the listing mode. */
void inventory_print_listing(const inventory *inv, FILE *out);

const char *inv_kind_name(inv_kind kind);
void inv_format_date(uint16_t date, uint16_t time, char out[20]);
void inv_format_attributes(uint8_t attributes, char out[8]);

#endif
