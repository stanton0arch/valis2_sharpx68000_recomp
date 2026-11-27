/*
 * Human68k FAT file system (read-only).
 *
 * Human68k volumes use the MS-DOS FAT structures, with these differences:
 *
 *  - the BIOS parameter block (BPB) is big-endian and starts at offset 0x12 of
 *    the boot sector, after a branch instruction and an OEM string:
 *      0x12 word  bytes per sector       0x18 word  root directory entries
 *      0x14 byte  sectors per cluster    0x1A word  total sectors
 *      0x15 byte  number of FATs         0x1C byte  media descriptor
 *      0x16 word  reserved sectors       0x1D byte  sectors per FAT
 *  - a file name has 8 + 10 characters: bytes 12-21 of a directory entry,
 *    reserved under MS-DOS, continue the 8-byte name and are zero-padded;
 *  - names are Shift-JIS. A first byte of 0x05 stands for 0xE5, the value
 *    that marks deleted entries.
 *
 * Directory entries and FAT tables are little-endian, as under MS-DOS.
 *
 * Some disks carry no BPB because their boot sector holds other data. Such a
 * volume is mounted with the standard 2HD layout when its first FAT starts
 * with the 2HD media descriptor.
 *
 * The volume only reads the memory it is given; it never modifies or owns it.
 */
#ifndef V2_DISK_HUMAN_FAT_H
#define V2_DISK_HUMAN_FAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    V2_FAT_DIRENT_SIZE = 32,
    V2_FAT_NAME_CAPACITY = 24,  /* 8 + 10 name bytes, '.', 3 extension bytes, NUL */
    V2_FAT_PATH_CAPACITY = 512, /* '/'-separated path below the root */
    V2_FAT_MAX_DEPTH = 16,
    V2_FAT_DELETED_MARK = 0xE5
};

enum {
    V2_FAT_ATTR_READ_ONLY = 0x01,
    V2_FAT_ATTR_HIDDEN = 0x02,
    V2_FAT_ATTR_SYSTEM = 0x04,
    V2_FAT_ATTR_VOLUME = 0x08,
    V2_FAT_ATTR_DIRECTORY = 0x10,
    V2_FAT_ATTR_ARCHIVE = 0x20
};

typedef struct v2_fat_layout {
    unsigned sector_size;
    unsigned sectors_per_cluster;
    unsigned fat_count;
    unsigned reserved_sectors;
    unsigned root_entries;
    unsigned total_sectors;
    unsigned media;
    unsigned sectors_per_fat;
    /* Derived values. */
    unsigned root_start;    /* first sector of the root directory */
    unsigned root_sectors;  /* sectors used by the root directory */
    unsigned data_start;    /* first sector of cluster 2 */
    unsigned cluster_count; /* data clusters, numbered 2 .. cluster_count + 1 */
    unsigned fat_bits;      /* 12 or 16 */
} v2_fat_layout;

typedef enum v2_fat_layout_source {
    V2_FAT_LAYOUT_BOOT_SECTOR, /* read from the BPB */
    V2_FAT_LAYOUT_DEFAULT_2HD  /* no usable BPB: standard 2HD layout */
} v2_fat_layout_source;

typedef struct v2_fat_volume {
    const uint8_t *data; /* sector 0 first */
    size_t size;
    v2_fat_layout layout;
    v2_fat_layout_source source;
    unsigned cluster_size; /* bytes */
} v2_fat_volume;

typedef enum v2_fat_status {
    V2_FAT_OK = 0,
    V2_FAT_NO_FILESYSTEM, /* neither a usable BPB nor a recognisable FAT */
    V2_FAT_CHAIN_LOOP,    /* a cluster chain loops (or is longer than the volume) */
    V2_FAT_CHAIN_BROKEN,  /* a chain reaches a free, bad or out-of-range cluster */
    V2_FAT_CHAIN_SHORT,   /* the chain holds fewer bytes than the file size */
    V2_FAT_CHAIN_LONG,    /* the chain has clusters beyond the file size */
    V2_FAT_TOO_DEEP,      /* directories nested deeper than V2_FAT_MAX_DEPTH */
    V2_FAT_NO_MEMORY
} v2_fat_status;

typedef struct v2_fat_dirent {
    char name[V2_FAT_NAME_CAPACITY]; /* raw "NAME.EXT" bytes (Shift-JIS), NUL-terminated */
    uint8_t raw[V2_FAT_DIRENT_SIZE];
    uint8_t attributes;
    uint16_t time; /* MS-DOS format: hours << 11 | minutes << 5 | seconds / 2 */
    uint16_t date; /* MS-DOS format: (year - 1980) << 9 | month << 5 | day */
    uint16_t first_cluster;
    uint32_t size;
    bool deleted; /* the first name byte is lost (it reads 0xE5) */
} v2_fat_dirent;

typedef struct v2_fat_stats {
    unsigned files;
    unsigned directories;
    unsigned deleted;
    unsigned labels;
    uint64_t file_bytes;
    unsigned clusters_free;
    unsigned clusters_allocated; /* neither free nor marked bad */
    unsigned clusters_bad;
    unsigned clusters_lost;       /* allocated but reachable from no entry */
    unsigned clusters_shared;     /* reachable from more than one entry */
    unsigned broken_chains;       /* entries whose chain is broken or does not match the size */
    unsigned fat_copy_mismatches; /* clusters whose FAT entry differs between copies */
} v2_fat_stats;

typedef enum v2_fat_recovery {
    V2_FAT_RECOVERY_EMPTY,        /* zero-length entry: nothing to recover */
    V2_FAT_RECOVERY_BACKUP_CHAIN, /* full chain found in another FAT copy, clusters still free */
    V2_FAT_RECOVERY_CONTIGUOUS,   /* assumed contiguous; every cluster is still free */
    V2_FAT_RECOVERY_PARTIAL,      /* only the leading clusters are still free */
    V2_FAT_RECOVERY_LOST          /* the first cluster is in use again or invalid */
} v2_fat_recovery;

/* Reads a BPB. Returns false when the boot sector holds no plausible one. */
bool v2_fat_parse_bpb(const uint8_t *boot, size_t size, v2_fat_layout *layout);
/* The layout of a standard X68000 2HD floppy (1232 sectors of 1024 bytes). */
void v2_fat_default_layout(v2_fat_layout *layout);

v2_fat_status v2_fat_mount(v2_fat_volume *volume, const uint8_t *data, size_t size);

/* Raw FAT entry of a cluster in one FAT copy (0 = the first one). */
unsigned v2_fat_get(const v2_fat_volume *volume, unsigned copy, unsigned cluster);
bool v2_fat_is_data_cluster(const v2_fat_volume *volume, unsigned value);
bool v2_fat_is_end(const v2_fat_volume *volume, unsigned value);
bool v2_fat_is_bad(const v2_fat_volume *volume, unsigned value);
/* Start of a cluster's data, or NULL for an invalid cluster number. */
const uint8_t *v2_fat_cluster_data(const v2_fat_volume *volume, unsigned cluster);

/*
 * Follows a chain in one FAT copy. clusters must hold at least cluster_count
 * entries; first == 0 yields an empty chain.
 */
v2_fat_status v2_fat_chain(const v2_fat_volume *volume, unsigned copy, unsigned first,
                           unsigned *clusters, size_t capacity, size_t *count);

/*
 * Reads the data of a live entry into a malloc'ed buffer. A directory yields
 * its whole chain. On V2_FAT_CHAIN_SHORT or V2_FAT_CHAIN_BROKEN the buffer
 * holds what could be read; on V2_FAT_CHAIN_LONG it holds the full file.
 */
v2_fat_status v2_fat_read(const v2_fat_volume *volume, const v2_fat_dirent *entry, uint8_t **data,
                          size_t *size);

/* Visits every entry, live and deleted, depth first. Return false to stop. */
typedef bool (*v2_fat_visitor)(void *context, const v2_fat_dirent *entry, const char *parent);
v2_fat_status v2_fat_walk(const v2_fat_volume *volume, v2_fat_visitor visit, void *context);

/* Counts entries and checks cluster usage across the whole volume. */
v2_fat_status v2_fat_scan(const v2_fat_volume *volume, v2_fat_stats *stats);

/* Best-effort recovery of a deleted file; see v2_fat_recovery. */
v2_fat_status v2_fat_recover(const v2_fat_volume *volume, const v2_fat_dirent *entry,
                             uint8_t **data, size_t *size, v2_fat_recovery *how);

/* Lists the free clusters of the first FAT in ascending order; returns their number. */
size_t v2_fat_free_clusters(const v2_fat_volume *volume, unsigned *clusters, size_t capacity);

const char *v2_fat_status_text(v2_fat_status status);
const char *v2_fat_recovery_text(v2_fat_recovery how);

#endif
