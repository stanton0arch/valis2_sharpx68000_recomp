/*
 * The game's disk set: the disk images of one directory, mounted together and
 * numbered the way the game numbers them, by the DISKNO.TXT file at the root
 * of each disk. Disks without a usable number get the lowest free numbers, in
 * file name order.
 */
#ifndef V2_DISK_DISK_SET_H
#define V2_DISK_DISK_SET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "base/fs.h"
#include "disk/disk_image.h"
#include "disk/human_fat.h"

enum { V2_DISK_SET_MAX = 16, V2_DISK_SET_MAX_IMAGE_SIZE = 8 * 1024 * 1024 };

typedef struct v2_game_disk {
    char path[V2_PATH_CAPACITY];
    uint8_t *file;
    size_t file_size;
    v2_disk_image image;
    v2_fat_volume volume;
    unsigned number;           /* 1-based; 0 while unnumbered */
    bool numbered_by_position; /* no usable DISKNO.TXT */
    bool mounted;
    char error[128]; /* why the disk is not mounted */
} v2_game_disk;

typedef struct v2_disk_set {
    v2_game_disk disks[V2_DISK_SET_MAX]; /* sorted by number once opened */
    size_t count;
    bool overflow; /* more images than V2_DISK_SET_MAX in the directory */
} v2_disk_set;

/*
 * Finds the "rom" directory: next to the executable, in the current
 * directory, then up to four levels above the executable. Writes its
 * absolute path.
 */
bool v2_disk_set_find_rom_dir(char *out, size_t capacity);

/* Mounts every .dim and .xdf image of a directory. Returns the number of mounted disks. */
size_t v2_disk_set_open_dir(v2_disk_set *set, const char *dir);
void v2_disk_set_close(v2_disk_set *set);

/* Mounted disk by number, or NULL. */
const v2_game_disk *v2_disk_set_disk(const v2_disk_set *set, unsigned number);

/*
 * Reads a file by its '/'-separated path below the root of a disk, ignoring
 * case. The data is malloc'ed. On failure, *why (when not NULL) explains.
 */
bool v2_disk_set_read(const v2_disk_set *set, unsigned number, const char *path, uint8_t **data,
                      size_t *size, const char **why);

/* Same lookup in one mounted volume. */
bool v2_fat_read_path(const v2_fat_volume *volume, const char *path, uint8_t **data, size_t *size,
                      const char **why);

/* Directory entry of a live file by path, as v2_fat_read_path finds it. */
bool v2_fat_find_path(const v2_fat_volume *volume, const char *path, v2_fat_dirent *entry);

#endif
