/*
 * The pictures with text of the game that a language replaces, as image
 * files of its directory (images/): Windows bitmaps (.bmp, 24-bit or
 * indexed, uncompressed), which any image editor opens and saves.
 *
 * Such a picture is a file of the game drawn in 16 colours, 4 bits a dot,
 * with its palette in another file: the image file shows it in those
 * colours; read back, each of its dots takes the colour of the palette it
 * is closest to (the original's own where the dot has the original's
 * colour, the palette having colours twice). A language's picture that is
 * the original is not replaced; one that differs is put in main memory when
 * the game starts (V2_IMAGE_AREA), and the rewritten routine that reads the
 * file puts it in the file's place.
 */
#ifndef V2_LANG_IMAGES_H
#define V2_LANG_IMAGES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "disk/disk_set.h"

/* Where the pictures of a language go in main memory (in the scripts' area). */
enum { V2_IMAGE_AREA = 0x148000, V2_IMAGE_AREA_SIZE = 0x7F00 };

typedef enum v2_image_id { V2_IMAGE_STATUS_BAR, V2_IMAGE_COUNT } v2_image_id;

typedef struct v2_image {
    const char *file;    /* in the language's images/ directory */
    const char *about;   /* what it is */
    unsigned disk;       /* the game's file: its disk, */
    const char *name;    /* its name, */
    const char *palette; /* the file of its palette (16 words) */
    uint16_t number;     /* the number the game reads it by (HNAME.TXT) */
    uint32_t extension;  /* its extension, as the program names it ("XGT ") */
    unsigned width, height;
    unsigned header; /* bytes before the dots */
} v2_image;

extern const v2_image v2_images[V2_IMAGE_COUNT];

/* RGB colours (8 bits each) of a palette of 16 X68000 colours (GGGGGRRRRRBBBBBI words). */
void v2_image_colours(const uint8_t palette[32], uint8_t rgb[16][3]);

/* A 24-bit bitmap of a picture's dots (4 bits each): malloc'ed bytes of the .bmp file. */
bool v2_image_to_bmp(const v2_image *im, const uint8_t *file, size_t size,
                     const uint8_t palette[32], uint8_t **bmp, size_t *bmp_size);

/*
 * The picture's file made from a bitmap (original: the original file, whose
 * header is kept and whose dots win a tie of colours): malloc'ed, the
 * original's size. False with why when the bitmap cannot be read or is not
 * the picture's size.
 */
bool v2_image_from_bmp(const v2_image *im, const uint8_t *bmp, size_t bmp_size,
                       const uint8_t *original, size_t original_size, const uint8_t palette[32],
                       uint8_t **file, char *why, size_t why_capacity);

/* What v2_images_install() did. */
typedef struct v2_images_report {
    unsigned replaced;
    size_t bytes;
} v2_images_report;

typedef void (*v2_image_report)(void *context, const char *file, unsigned line, const char *what);

/*
 * Puts the pictures of the language directory dir (NULL: none) that differ
 * from the original in memory. False when memory is too short.
 */
bool v2_images_install(const char *dir, const v2_disk_set *set, uint8_t *memory, size_t memory_size,
                       v2_image_report report, void *context, v2_images_report *done);

void v2_images_reset(void);

/* The language's picture for the file the game reads (number, extension): its address, or 0. */
uint32_t v2_image_for(uint16_t number, uint32_t extension);
/* Its size in bytes (the file's). */
uint32_t v2_image_size(uint16_t number, uint32_t extension);

#endif
