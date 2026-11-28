/*
 * Disk patches: an IPS patch applied to one disk image of the set, in memory.
 *
 * Patches made for this game (fan translations) are made against the raw
 * sector dump of a disk, the headerless XDF layout. The mounted image keeps
 * exactly that layout in memory whatever its container, so the patch is
 * applied there: a DIM file is patched correctly without removing its header,
 * and the image file itself is never modified.
 */
#ifndef V2_GAME_PATCH_H
#define V2_GAME_PATCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "disk/disk_set.h"

typedef struct game_patch_result {
    uint32_t crc32;       /* of the patch file */
    size_t records;
    size_t bytes_changed;
    unsigned files_changed; /* files whose contents differ after the patch */
    unsigned files_added;   /* files only present after the patch */
} game_patch_result;

/*
 * Applies the IPS patch to disk number `disk` and mounts its file system again.
 * Every changed file is logged. On failure nothing is modified and message
 * explains why.
 */
bool game_patch_disk(v2_disk_set *set, unsigned disk, const uint8_t *patch, size_t patch_size,
                     game_patch_result *result, char *message, size_t capacity);

#endif
