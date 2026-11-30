/*
 * The pictures with text that a language replaces (see images.h).
 */
#include "lang/images.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"

const v2_image v2_images[V2_IMAGE_COUNT] = {
    {"status_bar.bmp", "the status bar of the acts, its labels drawn (file 301, FUMT4B.XGT)", 2,
     "FUMT4B.XGT", "FUMT4B.XPA", 301, 0x58475420, 512, 32, 4},
};

enum { BMP_HEADER = 54 };

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
}

static uint32_t get16(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static uint32_t get32(const uint8_t *p)
{
    return get16(p) | get16(p + 2) << 16;
}

void v2_image_colours(const uint8_t palette[32], uint8_t rgb[16][3])
{
    for (unsigned i = 0; i < 16; ++i) {
        const unsigned word = (unsigned)palette[2 * i] << 8 | palette[2 * i + 1];
        const unsigned g = (word >> 11) & 0x1F;
        const unsigned r = (word >> 6) & 0x1F;
        const unsigned b = (word >> 1) & 0x1F;

        rgb[i][0] = (uint8_t)(r << 3 | r >> 2);
        rgb[i][1] = (uint8_t)(g << 3 | g >> 2);
        rgb[i][2] = (uint8_t)(b << 3 | b >> 2);
    }
}

/* The dot (x, y) of a picture's file: its colour index. */
static unsigned dot(const v2_image *im, const uint8_t *file, unsigned x, unsigned y)
{
    const uint8_t byte = file[im->header + (y * im->width + x) / 2];

    return (x & 1u) == 0 ? byte >> 4 : byte & 0x0Fu;
}

bool v2_image_to_bmp(const v2_image *im, const uint8_t *file, size_t size,
                     const uint8_t palette[32], uint8_t **bmp, size_t *bmp_size)
{
    const size_t row = ((size_t)im->width * 3 + 3) & ~(size_t)3;
    const size_t total = BMP_HEADER + row * im->height;
    uint8_t rgb[16][3];
    uint8_t *out;

    if (size < im->header + (size_t)im->width * im->height / 2) {
        return false;
    }
    out = calloc(1, total);
    if (out == NULL) {
        return false;
    }
    v2_image_colours(palette, rgb);
    out[0] = 'B';
    out[1] = 'M';
    put32(out + 2, (uint32_t)total);
    put32(out + 10, BMP_HEADER);
    put32(out + 14, 40);
    put32(out + 18, im->width);
    put32(out + 22, im->height);
    put16(out + 26, 1);
    put16(out + 28, 24);
    put32(out + 34, (uint32_t)(row * im->height));
    put32(out + 38, 2835);
    put32(out + 42, 2835);
    for (unsigned y = 0; y < im->height; ++y) {
        uint8_t *line = out + BMP_HEADER + row * (im->height - 1u - y);

        for (unsigned x = 0; x < im->width; ++x) {
            const unsigned c = dot(im, file, x, y);

            line[3 * x] = rgb[c][2];
            line[3 * x + 1] = rgb[c][1];
            line[3 * x + 2] = rgb[c][0];
        }
    }
    *bmp = out;
    *bmp_size = total;
    return true;
}

/* The colour of dot (x, y) of a bitmap (top row first), RGB. */
typedef struct bitmap {
    const uint8_t *data;
    size_t size;
    unsigned width, height, bits;
    bool top_down;
    size_t offset, row;
    const uint8_t *palette; /* BGRA entries for 8 bits or fewer */
    unsigned colours;
} bitmap;

static bool open_bitmap(bitmap *b, const uint8_t *data, size_t size, char *why, size_t capacity)
{
    int32_t height;

    memset(b, 0, sizeof *b);
    if (size < BMP_HEADER || data[0] != 'B' || data[1] != 'M' || get32(data + 14) < 40) {
        snprintf(why, capacity, "not a Windows bitmap");
        return false;
    }
    b->data = data;
    b->size = size;
    b->width = get32(data + 18);
    height = (int32_t)get32(data + 22);
    b->top_down = height < 0;
    b->height = (unsigned)(height < 0 ? -height : height);
    b->bits = get16(data + 28);
    b->offset = get32(data + 10);
    if (get16(data + 26) != 1 || get32(data + 30) != 0 ||
        (b->bits != 4 && b->bits != 8 && b->bits != 24 && b->bits != 32)) {
        snprintf(why, capacity, "a bitmap of 4, 8, 24 or 32 bits a dot, not compressed, is needed");
        return false;
    }
    b->row = (((size_t)b->width * b->bits + 31) / 32) * 4;
    if (b->bits <= 8) {
        b->colours = get32(data + 46) != 0 ? get32(data + 46) : 1u << b->bits;
        b->palette = data + 14 + get32(data + 14);
        if ((size_t)(b->palette - data) + 4u * b->colours > size) {
            snprintf(why, capacity, "the bitmap's palette is cut short");
            return false;
        }
    }
    if (b->offset + b->row * b->height > size) {
        snprintf(why, capacity, "the bitmap is cut short");
        return false;
    }
    return true;
}

static void bitmap_dot(const bitmap *b, unsigned x, unsigned y, uint8_t rgb[3])
{
    const uint8_t *line = b->data + b->offset + b->row * (b->top_down ? y : b->height - 1u - y);
    unsigned index;

    switch (b->bits) {
    case 24:
    case 32: {
        const uint8_t *p = line + (size_t)x * (b->bits / 8);

        rgb[0] = p[2];
        rgb[1] = p[1];
        rgb[2] = p[0];
        return;
    }
    case 8:
        index = line[x];
        break;
    default:
        index = (x & 1u) == 0 ? line[x / 2] >> 4 : line[x / 2] & 0x0Fu;
        break;
    }
    if (index >= b->colours) {
        index = 0;
    }
    rgb[0] = b->palette[4 * index + 2];
    rgb[1] = b->palette[4 * index + 1];
    rgb[2] = b->palette[4 * index];
}

bool v2_image_from_bmp(const v2_image *im, const uint8_t *bmp, size_t bmp_size,
                       const uint8_t *original, size_t original_size, const uint8_t palette[32],
                       uint8_t **file, char *why, size_t why_capacity)
{
    bitmap b;
    uint8_t rgb[16][3];
    uint8_t *out;

    if (original_size < im->header + (size_t)im->width * im->height / 2) {
        snprintf(why, why_capacity, "the original is too short");
        return false;
    }
    if (!open_bitmap(&b, bmp, bmp_size, why, why_capacity)) {
        return false;
    }
    if (b.width != im->width || b.height != im->height) {
        snprintf(why, why_capacity, "%ux%u dots expected, not %ux%u", im->width, im->height,
                 b.width, b.height);
        return false;
    }
    out = malloc(original_size);
    if (out == NULL) {
        snprintf(why, why_capacity, "out of memory");
        return false;
    }
    memcpy(out, original, original_size);
    v2_image_colours(palette, rgb);
    for (unsigned y = 0; y < im->height; ++y) {
        for (unsigned x = 0; x < im->width; ++x) {
            const unsigned was = dot(im, original, x, y);
            uint8_t c[3];
            unsigned best = was;

            bitmap_dot(&b, x, y, c);
            if (memcmp(c, rgb[was], 3) != 0) {
                long best_distance = -1;

                for (unsigned i = 0; i < 16; ++i) {
                    const long dr = (long)c[0] - rgb[i][0];
                    const long dg = (long)c[1] - rgb[i][1];
                    const long db = (long)c[2] - rgb[i][2];
                    const long distance = dr * dr + dg * dg + db * db;

                    if (best_distance < 0 || distance < best_distance) {
                        best_distance = distance;
                        best = i;
                    }
                }
            }
            {
                uint8_t *byte = out + im->header + (y * im->width + x) / 2;

                *byte = (x & 1u) == 0 ? (uint8_t)((*byte & 0x0Fu) | best << 4)
                                      : (uint8_t)((*byte & 0xF0u) | best);
            }
        }
    }
    *file = out;
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * The pictures in use
 */

static uint32_t g_at[V2_IMAGE_COUNT];
static uint32_t g_size[V2_IMAGE_COUNT];

void v2_images_reset(void)
{
    memset(g_at, 0, sizeof g_at);
    memset(g_size, 0, sizeof g_size);
}

uint32_t v2_image_for(uint16_t number, uint32_t extension)
{
    for (unsigned i = 0; i < V2_IMAGE_COUNT; ++i) {
        if (v2_images[i].number == number && v2_images[i].extension == extension) {
            return g_at[i];
        }
    }
    return 0;
}

uint32_t v2_image_size(uint16_t number, uint32_t extension)
{
    for (unsigned i = 0; i < V2_IMAGE_COUNT; ++i) {
        if (v2_images[i].number == number && v2_images[i].extension == extension) {
            return g_size[i];
        }
    }
    return 0;
}

bool v2_images_install(const char *dir, const v2_disk_set *set, uint8_t *memory, size_t memory_size,
                       v2_image_report report, void *context, v2_images_report *done)
{
    size_t used = 0;

    v2_images_reset();
    memset(done, 0, sizeof *done);
    if (memory_size < (size_t)V2_IMAGE_AREA + V2_IMAGE_AREA_SIZE) {
        return false;
    }
    for (unsigned i = 0; dir != NULL && i < V2_IMAGE_COUNT; ++i) {
        const v2_image *im = &v2_images[i];
        char images[V2_PATH_CAPACITY];
        char path[V2_PATH_CAPACITY];
        uint8_t *bmp = NULL;
        size_t bmp_size = 0;
        uint8_t *original = NULL;
        size_t original_size = 0;
        uint8_t *palette = NULL;
        size_t palette_size = 0;
        uint8_t *made = NULL;
        const char *reason = NULL;
        char why[160];

        if (!v2_path_join(images, sizeof images, dir, "images") ||
            !v2_path_join(path, sizeof path, images, im->file) ||
            !v2_fs_read_file(path, 16u * 1024u * 1024u, &bmp, &bmp_size)) {
            continue;
        }
        if (!v2_disk_set_read(set, im->disk, im->name, &original, &original_size, &reason) ||
            !v2_disk_set_read(set, im->disk, im->palette, &palette, &palette_size, &reason) ||
            palette_size < 32) {
            if (report != NULL) {
                report(context, im->file, 0, "the original picture cannot be read from the disks");
            }
        } else if (!v2_image_from_bmp(im, bmp, bmp_size, original, original_size, palette, &made,
                                      why, sizeof why)) {
            if (report != NULL) {
                report(context, im->file, 0, why);
            }
        } else if (memcmp(made, original, original_size) != 0 &&
                   used + original_size <= V2_IMAGE_AREA_SIZE) {
            g_at[i] = V2_IMAGE_AREA + (uint32_t)used;
            g_size[i] = (uint32_t)original_size;
            memcpy(memory + g_at[i], made, original_size);
            used += (original_size + 1u) & ~(size_t)1;
            ++done->replaced;
        }
        free(made);
        free(palette);
        free(original);
        free(bmp);
    }
    done->bytes = used;
    return true;
}
