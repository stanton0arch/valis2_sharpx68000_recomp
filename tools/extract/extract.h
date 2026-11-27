/*
 * Extraction of the disk images: identification, listing and output files.
 *
 * Output layout, below the output directory, for each disk N:
 *
 *   diskN/files/...        every file as stored, directory tree kept
 *   diskN/unpacked/...     decoded .A68 files: NAME.A68.z (program) or NAME.A68.bin
 *   diskN/text/...         UTF-8 copies of the Shift-JIS text files
 *   diskN/deleted/...      recovered deleted files (best effort) and UTF-8 copies
 *   diskN/boot_sector.bin  first sector
 *   diskN/free_space.bin   unallocated clusters, concatenated (map in free_space.txt)
 */
#ifndef V2_TOOLS_EXTRACT_EXTRACT_H
#define V2_TOOLS_EXTRACT_EXTRACT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "disk/disk_image.h"
#include "disk/human_fat.h"
#include "extract/inventory.h"

enum { EXTRACT_MAX_IMAGE_SIZE = 8 * 1024 * 1024 };

typedef struct extract_options {
    const char *output_dir; /* NULL: list only, write nothing */
    bool recover;           /* recover deleted files and dump the free space */
} extract_options;

typedef struct extract_source {
    uint8_t *file;
    size_t file_size;
    v2_disk_image image;
    v2_fat_volume volume;
} extract_source;

/* Reads, fingerprints and mounts one image; fills inv->disks[index]. */
bool extract_open(inventory *inv, size_t index, const char *path, extract_source *source);
void extract_close(extract_source *source);

/* Gives every disk a unique number and folder, then sorts disks and sources by number. */
bool extract_assign_numbers(inventory *inv, extract_source *sources);

/* Lists one readable disk and, unless listing only, writes its files. */
bool extract_contents(inventory *inv, size_t index, const extract_source *source,
                      const extract_options *options);

#endif
