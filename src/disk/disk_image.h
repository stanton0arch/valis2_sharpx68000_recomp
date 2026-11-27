/*
 * Floppy disk image containers.
 *
 * Two containers are understood:
 *
 *  - DIM: a 256-byte header followed by the tracks flagged as present in the
 *    header. Header layout: offset 0 media type, offsets 1-170 one byte per
 *    track (non-zero when the track is stored), offset 0xAB the signature
 *    "DIFC HEADER". Tracks are stored in cylinder/head order, each track being
 *    its sectors in order.
 *  - XDF: a raw dump of every sector, no header.
 *
 * Only the X68000 2HD format is supported (DIM media type 0): 77 cylinders,
 * 2 heads, 8 sectors of 1024 bytes per track, 1232 sectors in total.
 *
 * Both containers are turned into a linear array of sectors in
 * cylinder/head/sector order, which is the order Human68k numbers logical
 * sectors in. Tracks missing from a DIM file read as zeros.
 */
#ifndef V2_DISK_DISK_IMAGE_H
#define V2_DISK_DISK_IMAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    V2_DIM_HEADER_SIZE = 256,
    V2_DIM_MAX_TRACKS = 170,
    V2_DIM_SIGNATURE_OFFSET = 0xAB,
    V2_DIM_MEDIA_2HD = 0,
    V2_XDF_2HD_SIZE = 77 * 2 * 8 * 1024
};

typedef enum v2_image_container { V2_CONTAINER_DIM, V2_CONTAINER_XDF } v2_image_container;

typedef struct v2_disk_geometry {
    unsigned cylinders;
    unsigned heads;
    unsigned sectors_per_track;
    unsigned sector_size;
} v2_disk_geometry;

typedef struct v2_disk_image {
    v2_image_container container;
    unsigned media_type; /* DIM media type byte (V2_DIM_MEDIA_2HD for XDF) */
    v2_disk_geometry geometry;
    unsigned track_count;    /* cylinders * heads */
    unsigned tracks_present; /* tracks stored in the file */
    size_t trailing_bytes;   /* bytes after the last stored track, ignored */
    size_t sector_count;
    size_t size;   /* sector_count * sector_size */
    uint8_t *data; /* linear sector data, owned by the image */
    bool track_present[V2_DIM_MAX_TRACKS];
} v2_disk_image;

typedef enum v2_image_status {
    V2_IMAGE_OK = 0,
    V2_IMAGE_UNKNOWN_CONTAINER, /* neither a DIM header nor the size of an XDF dump */
    V2_IMAGE_UNSUPPORTED_MEDIA, /* DIM media type other than 2HD */
    V2_IMAGE_TRUNCATED,         /* fewer bytes than the header announces */
    V2_IMAGE_NO_MEMORY
} v2_image_status;

/* Parses a container held in memory. On success the image owns a copy of the sectors. */
v2_image_status v2_disk_image_parse(const uint8_t *file, size_t size, v2_disk_image *image);
void v2_disk_image_free(v2_disk_image *image);

/* Sector by logical number (0-based), or NULL when out of range. */
const uint8_t *v2_disk_image_sector(const v2_disk_image *image, size_t lba);

const char *v2_image_status_text(v2_image_status status);
const char *v2_image_container_name(v2_image_container container);
/* Name of a DIM media type ("2HD", "2HC"...), or "unknown". */
const char *v2_dim_media_name(unsigned media_type);

#endif
