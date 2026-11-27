/*
 * Floppy disk image containers (DIM, XDF).
 */
#include "disk/disk_image.h"

#include <stdlib.h>
#include <string.h>

static const char k_dim_signature[] = "DIFC HEADER";

static void set_2hd_geometry(v2_disk_image *image)
{
    image->geometry.cylinders = 77;
    image->geometry.heads = 2;
    image->geometry.sectors_per_track = 8;
    image->geometry.sector_size = 1024;
    image->track_count = image->geometry.cylinders * image->geometry.heads;
    image->sector_count = (size_t)image->track_count * image->geometry.sectors_per_track;
    image->size = image->sector_count * image->geometry.sector_size;
}

static bool is_dim(const uint8_t *file, size_t size)
{
    return size >= V2_DIM_HEADER_SIZE &&
           memcmp(file + V2_DIM_SIGNATURE_OFFSET, k_dim_signature, sizeof k_dim_signature - 1) == 0;
}

static v2_image_status parse_dim(const uint8_t *file, size_t size, v2_disk_image *image)
{
    const uint8_t *flags = file + 1;
    size_t track_size;
    size_t expected;
    const uint8_t *source;

    image->container = V2_CONTAINER_DIM;
    image->media_type = file[0];
    if (image->media_type != V2_DIM_MEDIA_2HD) {
        return V2_IMAGE_UNSUPPORTED_MEDIA;
    }
    set_2hd_geometry(image);
    track_size = (size_t)image->geometry.sectors_per_track * image->geometry.sector_size;

    for (unsigned t = 0; t < image->track_count; ++t) {
        image->track_present[t] = flags[t] != 0;
        image->tracks_present += image->track_present[t] ? 1u : 0u;
    }
    expected = V2_DIM_HEADER_SIZE + (size_t)image->tracks_present * track_size;
    if (size < expected) {
        return V2_IMAGE_TRUNCATED;
    }
    image->trailing_bytes = size - expected;

    image->data = calloc(1, image->size);
    if (image->data == NULL) {
        return V2_IMAGE_NO_MEMORY;
    }
    source = file + V2_DIM_HEADER_SIZE;
    for (unsigned t = 0; t < image->track_count; ++t) {
        if (image->track_present[t]) {
            memcpy(image->data + (size_t)t * track_size, source, track_size);
            source += track_size;
        }
    }
    return V2_IMAGE_OK;
}

static v2_image_status parse_xdf(const uint8_t *file, size_t size, v2_disk_image *image)
{
    if (size != V2_XDF_2HD_SIZE) {
        return V2_IMAGE_UNKNOWN_CONTAINER;
    }
    image->container = V2_CONTAINER_XDF;
    image->media_type = V2_DIM_MEDIA_2HD;
    set_2hd_geometry(image);
    image->tracks_present = image->track_count;
    for (unsigned t = 0; t < image->track_count; ++t) {
        image->track_present[t] = true;
    }
    image->data = malloc(image->size);
    if (image->data == NULL) {
        return V2_IMAGE_NO_MEMORY;
    }
    memcpy(image->data, file, image->size);
    return V2_IMAGE_OK;
}

v2_image_status v2_disk_image_parse(const uint8_t *file, size_t size, v2_disk_image *image)
{
    v2_image_status status;

    memset(image, 0, sizeof *image);
    status = is_dim(file, size) ? parse_dim(file, size, image) : parse_xdf(file, size, image);
    if (status != V2_IMAGE_OK) {
        v2_disk_image_free(image);
        image->container = is_dim(file, size) ? V2_CONTAINER_DIM : V2_CONTAINER_XDF;
        image->media_type = is_dim(file, size) ? file[0] : 0;
    }
    return status;
}

void v2_disk_image_free(v2_disk_image *image)
{
    free(image->data);
    memset(image, 0, sizeof *image);
}

const uint8_t *v2_disk_image_sector(const v2_disk_image *image, size_t lba)
{
    if (image->data == NULL || lba >= image->sector_count) {
        return NULL;
    }
    return image->data + lba * image->geometry.sector_size;
}

const char *v2_image_status_text(v2_image_status status)
{
    switch (status) {
    case V2_IMAGE_OK:
        return "ok";
    case V2_IMAGE_UNKNOWN_CONTAINER:
        return "not a DIM image nor a 2HD XDF dump";
    case V2_IMAGE_UNSUPPORTED_MEDIA:
        return "unsupported DIM media type (only 2HD is supported)";
    case V2_IMAGE_TRUNCATED:
        return "image is shorter than its header announces";
    case V2_IMAGE_NO_MEMORY:
        return "out of memory";
    }
    return "unknown error";
}

const char *v2_image_container_name(v2_image_container container)
{
    return (container == V2_CONTAINER_DIM) ? "DIM" : "XDF";
}

const char *v2_dim_media_name(unsigned media_type)
{
    switch (media_type) {
    case 0:
        return "2HD";
    case 1:
        return "2HS";
    case 2:
        return "2HC";
    case 3:
        return "2HDE";
    case 9:
        return "2HQ";
    case 17:
        return "N88";
    default:
        return "unknown";
    }
}
