/*
 * Files by number, and pictures (act.h). The opening (GLANG) carries an
 * exact copy of the picture loader, with a decoder of its own: the shared
 * routines are written once, each copy's addresses in a picture_copy.
 *
 * The list of names (HNAME.TXT, read to NAMES at start) has a line per file:
 * its number, its name (8 characters), the disk and the drive it is on, and
 * a letter (P: a picture whose name is kept). To load file n, the reader
 * finds the line of n (V_FILE_NUMBER), makes the name with the extension the
 * caller gives (V_FILE_EXTENSION: 3 characters and the attribute) and reads
 * it to V_FILE_ADDRESS; when it is not on the disk in the drive, the right
 * disk is asked for, and it is read again. (VAL1 alone.)
 *
 * A picture is a set of files of the same name: the dots (.A68 packed with
 * LZSS, .XGD unpacked, .X68 packed by runs of words) and the palette (.XPA,
 * 256 colours, or .XSP, 16), from the drive B or, failing that, its directory
 * DATA or those of drive A. The dots start with the width and the height
 * (little-endian words), then a byte or a nibble a dot; they are drawn into
 * the graphic page at a place of the picture's own. The kind of the picture
 * says what to do: 2 draw the dots read before, 3 and 5 a byte a dot (5: the
 * dots and palette kept in text VRAM before), 1 and 4 a nibble a dot on lines
 * drawn twice (4: kept in text VRAM), 1 and 4 without drawing.
 */
#include <stddef.h>

#include "valis2/act.h"

#include "lang/images.h"

/* Where one copy of the picture loader keeps its things (listing addresses). */
typedef struct picture_copy picture_copy;
struct picture_copy {
    const fs_copy *fs;
    /* The LZSS decoder of the dots; stack: the stack pointer it would start with. */
    void (*unpack)(v2r_ctx *r, const picture_copy *c, uint32_t stack);
    uint32_t names_name, names_buffer; /* the list of names: its file, where it is read */
    uint32_t name_found;               /* long: where the picture's name is */
    uint32_t page;                     /* long: the graphic page drawn to */
    uint32_t picture_kind;             /* word */
    uint32_t palette_only;             /* word: set: the palette alone */
    uint32_t picture_failed;           /* word */
    uint32_t drive_tries;              /* word: the other places tried for the dots */
    uint32_t dots_kind;                /* word: 0 .A68, 1 .XGD, 2 .X68 */
    uint32_t palette_kind;             /* word: 0 .XPA, 1 .XSP */
    uint32_t packed_at;                /* long: where the dots are read */
    uint32_t palette_at;               /* long: where the palette is read */
    uint32_t kept_end;                 /* long: the end mark of the list of pictures kept */
    uint32_t unpack_from;              /* long: the decoder's input */
    uint32_t unpack_flag;              /* word */
    uint32_t picture_x, picture_y;     /* words: the picture's place in the page */
    uint32_t width, height2;           /* words: its width and twice its height */
    uint32_t dots_at;                  /* long: the dots */
    uint32_t fade;                     /* word: set: drawn in eight steps after a fade */
    uint32_t fade_steps;
    uint32_t draw_step;     /* word: the step drawn */
    uint32_t draw_zeros;    /* word: set: nibbles of 0 drawn too */
    uint32_t draw_at;       /* long: where the picture is drawn */
    uint32_t colour_blocks; /* word: set: the picture takes a block of 16 colours */
    uint32_t colour_block;  /* word: which, turning from 2 to 15 */
    uint32_t palette_copy;  /* the palette kept, by blocks of 16 */
    uint32_t graphic_palette_copy;
    uint32_t kept_list;                /* pictures kept: dots and palette addresses, a word each */
    uint32_t kept_free;                /* long: the next free byte where they are kept */
    uint32_t kept_count;               /* word */
    uint32_t kept_zone, kept_zone_end; /* longs: the zone of text VRAM in use, and its end */
    uint32_t dots;                     /* the dots unpacked */
    uint32_t dots_expanded;
    uint32_t palette_area; /* where a palette is read */
    uint32_t ipl[5];       /* the five names of a picture's files: A68, XGD, X68, XPA, XSP */
    uint32_t subdirectory; /* the name DATA */
    /* Routines of the copy's program called translated. */
    uint32_t super_enter, super_leave, palette_from_table, gjiwa_step, draw_x68;
};

/* VAL1 alone: files by number. */
enum {
    NAMES = 0x09CF78,        /* the list of names, as read */
    V_NAMES_AT = 0x08B102,   /* long: the script engine's text pointer, in the list */
    V_NAME_TO = 0x09EB84,    /* long: where the name found goes */
    V_NAME_FOUND = 0x091974, /* long: where the picture's name is */
    NAME = 0x090F10,         /* the name made: 8 characters, an extension, an attribute, 0 */
    V_NUMBER_SOUGHT = 0x09EB80,
    V_NUMBER_READ = 0x09EB82,
    V_FILE_NUMBER = 0x090F24,    /* word: the file asked for */
    V_FILE_EXTENSION = 0x091072, /* long: its extension and attribute */
    V_FILE_ADDRESS = 0x09106E,   /* long: where it goes */
    V_SCRIPT_STOPS = 0x09B79E,   /* word: set while a text is read by the script engine */
    WORD = 0x08B482,             /* the word the script engine read */
    V_WORD_AT = 0x08AF84,        /* long: the word parse_decimal reads */
    V_NUMBER_TO = 0x08B072,      /* long: where it writes the number */
    V_DISK_WANTED = 0x091184,
    V_DRIVE_WANTED = 0x091186,
    V_PICTURE_NAMED = 0x08966E, /* word: set: the name kept (letter P) */
    PICTURE_NAME = 0x089670,
    V_SAVED_NAME = 0x09EB78, /* longs: kept while the disk is changed */
    V_SAVED_BUFFER = 0x09EB7C,
    V_UNPACK_TO = 0x09FB6C,   /* long: the decoder's output */
    PICTURE_PLACES = 0x090FA8 /* (x, y) words by file number modulo 5, from 1 */
};

/* The opening's decoder. */
enum {
    G_UNPACK_OUT = 0x0481AE,     /* long: where it writes (the dots) */
    G_UNPACK_STACK = 0x0481F0,   /* long: the stack pointer kept */
    G_UNPACK_SIZE = 0x0491F0,    /* long: the size unpacked */
    G_UNPACK_CLEARED = 0x0EE000, /* 4 KiB cleared first */
    G_WINDOW = 0x05D9BA,         /* its window of 4 KiB */
    G_WINDOW_END = 0x05E9BA,
    G_UNPACK = 0x047FEE,
    G_UNPACK_OPEN = 0x04810A /* the development path: B:\SAMPLE.LZ5 read through the DOS */
};

static uint8_t rd8(v2r_ctx *r, uint32_t address)
{
    return o_rd8(r, address);
}

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return o_rd16(r, address);
}

static uint32_t rd32(v2r_ctx *r, uint32_t address)
{
    return o_rd32(r, address);
}

static void wr8(v2r_ctx *r, uint32_t address, uint8_t value)
{
    v2r_wr8(r, address, value);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    o_wr16(r, address, value);
}

static void wr32(v2r_ctx *r, uint32_t address, uint32_t value)
{
    o_wr32(r, address, value);
}

static uint32_t low_word(uint32_t reg, uint32_t value)
{
    return (reg & 0xFFFF0000u) | (value & 0xFFFFu);
}

/* Eight bytes copied (two longs), A0 and A1 left past them. */
static void copy8(v2r_ctx *r, uint32_t from, uint32_t to)
{
    wr32(r, to, rd32(r, from));
    wr32(r, to + 4u, rd32(r, from + 4u));
    v2r_set_a(r, 0, from + 8u);
    v2r_set_a(r, 1, to + 8u);
}

/* ---------------------------------------------------------------------------------------------
 * VAL1: files by number
 */

/* The number of the word read written to where. */
static void read_number(v2r_ctx *r, uint32_t where)
{
    wr32(r, V_WORD_AT, WORD);
    wr32(r, V_NUMBER_TO, where);
    v2r_call(r, PARSE_DECIMAL);
}

/*
 * The line of file V_NUMBER_SOUGHT in the list: its name copied to
 * (V_NAME_TO), its disk and drive to V_DISK_WANTED and V_DRIVE_WANTED; P
 * after them keeps the name as that of a picture.
 */
static void find_name(v2r_ctx *r)
{
    wr16(r, V_SCRIPT_STOPS, 0xFF);
    for (;;) {
        uint32_t at;

        v2r_call(r, READ_WORD);
        read_number(r, V_NUMBER_READ);
        v2r_set_d16(r, 0, rd16(r, V_NUMBER_READ));
        if ((uint16_t)v2r_d(r, 0) == rd16(r, V_NUMBER_SOUGHT)) {
            break;
        }
        /* The next line: past a CR followed by an LF. */
        at = rd32(r, V_NAMES_AT);
        for (;;) {
            if (rd8(r, at++) != 0x0D) {
                continue;
            }
            if (rd8(r, at++) == 0x0A) {
                break;
            }
        }
        v2r_set_a(r, 0, at);
        wr32(r, V_NAMES_AT, at);
    }
    v2r_call(r, READ_WORD);
    copy8(r, WORD, rd32(r, V_NAME_TO));
    v2r_call(r, READ_WORD);
    read_number(r, V_DISK_WANTED);
    v2r_call(r, READ_WORD);
    read_number(r, V_DRIVE_WANTED);
    v2r_call(r, READ_WORD);
    if (rd8(r, WORD) != 'P') {
        wr16(r, V_PICTURE_NAMED, 0);
        return;
    }
    wr16(r, V_PICTURE_NAMED, 0xFF);
    copy8(r, rd32(r, V_NAME_TO), PICTURE_NAME);
}

/* The file named read to the buffer, the right disk asked for until it is found (probes only:
 * it loops on its first instruction). */
static void read_named(v2r_ctx *r)
{
    const fs_copy *fs = &v2_fs_val1;

    for (;;) {
        fs_open(r);
        if (rd16(r, fs->index) != 0xFFFF) {
            fs_read_file(r);
            return;
        }
        wr32(r, V_SAVED_NAME, rd32(r, fs->name));
        wr32(r, V_SAVED_BUFFER, rd32(r, fs->buffer));
        fs_check_disk(r);
        wr32(r, fs->name, rd32(r, V_SAVED_NAME));
        wr32(r, fs->buffer, rd32(r, V_SAVED_BUFFER));
    }
}

/*
 * File V_FILE_NUMBER, extension V_FILE_EXTENSION, read to V_FILE_ADDRESS; a
 * language's picture of that file (lang/images.h) then put in its place.
 */
void load_file(v2r_ctx *r)
{
    uint16_t number;
    uint32_t extension;
    uint32_t to;
    uint32_t picture;

    wr32(r, V_NAMES_AT, NAMES);
    wr32(r, V_NAME_TO, NAME);
    wr32(r, V_NAME_FOUND, NAME);
    number = rd16(r, V_FILE_NUMBER);
    wr16(r, V_NUMBER_SOUGHT, number);
    find_name(r);
    extension = rd32(r, V_FILE_EXTENSION);
    wr32(r, NAME + 8u, extension);
    wr16(r, NAME + 12u, 0);
    v2r_set_a(r, 0, NAME + 14u);
    wr32(r, v2_fs_val1.name, NAME);
    to = rd32(r, V_FILE_ADDRESS);
    wr32(r, v2_fs_val1.buffer, to);
    read_named(r);
    picture = v2_image_for(number, extension);
    if (picture != 0) {
        const uint32_t size = v2_image_size(number, extension);

        for (uint32_t i = 0; i < size; ++i) {
            v2r_wr8(r, to + i, v2r_rd8(r, picture + i));
        }
    }
}

/* VAL1's LZSS decoder from V_UNPACK_FROM to V_UNPACK_TO. */
void unpack_picture(v2r_ctx *r)
{
    v2r_set_a(r, 1, rd32(r, 0x09FB70));
    v2r_set_a(r, 2, rd32(r, V_UNPACK_TO));
    v2r_call(r, LZSS_UNPACK);
}

static void unpack_val1(v2r_ctx *r, const picture_copy *c, uint32_t stack)
{
    (void)c;
    (void)stack;
    unpack_picture(r);
}

/*
 * The opening's decoder (when its flag is set): the packed dots (from the
 * long at +4, the size unpacked, then the data at +8) unpacked to the dots,
 * with a window of 4 KiB filled first (13 times each byte, each byte up, then
 * down, 128 zeros, spaces) and 4 KiB of memory at $EE000 cleared. The window
 * at 4078, flag bits from the lowest, a reference of 12 bits of place and 4
 * of length (plus 3); the end tested after each byte. Every register put back
 * but A0, the output. Without its flag, it unpacks a file of drive B through
 * DOS and ends the program: left to the translated code (never compared).
 * It keeps its stack pointer in memory (below the registers it saves): stack
 * is the one it starts with.
 */
static void unpack_glang(v2r_ctx *r, const picture_copy *c, uint32_t stack)
{
    const uint32_t out = rd32(r, G_UNPACK_OUT);
    uint32_t in;
    uint32_t size;
    uint32_t window = G_WINDOW;
    uint8_t flags = 0;
    uint8_t bit = 0x80;

    unsigned cost;

    if (rd16(r, c->unpack_flag) == 0) {
        v2r_call(r, G_UNPACK);
        return;
    }
    cost = v2r_access_cost(r, 35); /* a bit tested, the end tested, at each byte */
    wr32(r, G_UNPACK_STACK, stack - 60u); /* below the 15 registers saved */
    in = rd32(r, c->unpack_from) + 4u;
    size = rd32(r, in);
    in += 4u;
    wr32(r, G_UNPACK_SIZE, size);
    for (uint32_t i = 0; i < 0x400u; ++i) {
        wr32(r, G_UNPACK_CLEARED + 4u * i, 0);
    }
    for (unsigned value = 0; value < 256; ++value) {
        for (unsigned n = 0; n < 13; ++n) {
            wr8(r, window++, (uint8_t)value);
        }
    }
    for (unsigned value = 0; value < 256; ++value) {
        wr8(r, window++, (uint8_t)value);
    }
    for (unsigned value = 256; value-- > 0;) {
        wr8(r, window++, (uint8_t)value);
    }
    for (unsigned n = 0; n < 0x80; ++n) {
        wr8(r, window++, 0);
    }
    for (unsigned n = 0; n < 0x6E; ++n) {
        wr8(r, window++, ' ');
    }
    {
        uint32_t to = out;

        for (;;) {
            uint8_t first;

            bit = (uint8_t)(bit << 1 | bit >> 7);
            if (bit == 0x01) {
                flags = rd8(r, in++);
            }
            first = rd8(r, in++);
            if ((flags & bit) != 0) {
                /* A byte as it is. */
                wr8(r, to++, first);
                if (--size == 0) {
                    break;
                }
                wr8(r, window++, first);
                if (window == G_WINDOW_END) {
                    window = G_WINDOW;
                }
            } else {
                /* A reference: 12 bits of place in the window, 4 of length. */
                const uint8_t second = rd8(r, in++);
                uint32_t from = G_WINDOW + (((uint32_t)second << 4 & 0xF00u) | first);
                unsigned count = (second & 0xFu) + 3u;
                bool done = false;

                while (count-- > 0) {
                    const uint8_t byte = rd8(r, from++);

                    wr8(r, to++, byte);
                    if (--size == 0) {
                        done = true;
                        break;
                    }
                    if (from == G_WINDOW_END) {
                        from = G_WINDOW;
                    }
                    wr8(r, window++, byte);
                    if (window == G_WINDOW_END) {
                        window = G_WINDOW;
                    }
                }
                if (done) {
                    break;
                }
            }
        }
    }
    v2r_set_a(r, 0, out);
    v2r_access_cost(r, cost);
}

/*
 * The start of the opening's decoder: A2 at the data (past the size, a long
 * at +4 of the packed dots), D6 the size. Without its flag, the file of the
 * development path read first through the DOS (never compared).
 */
static void unpack_glang_header(v2r_ctx *r)
{
    uint32_t in;

    if (rd16(r, 0x0481BA) == 0) {
        v2r_call(r, G_UNPACK_OPEN); /* the registers kept around it */
    }
    in = rd32(r, 0x0481B2) + 4u;
    v2r_set_d(r, 6, rd32(r, in));
    v2r_set_a(r, 2, in + 4u);
}

/* ---------------------------------------------------------------------------------------------
 * Both copies: the list of names, pictures
 */

/* The list of names read from drive A at start. */
static void load_names(v2r_ctx *r, const picture_copy *c)
{
    fs_drive_a_of(r, c->fs);
    wr32(r, c->fs->name, c->names_name);
    fs_open_of(r, c->fs);
    if (rd16(r, c->fs->index) == 0xFFFF) {
        return;
    }
    wr32(r, c->fs->buffer, c->names_buffer);
    fs_read_file_of(r, c->fs);
}

/* The picture's name copied to A1 (the name of one of its files). */
static void picture_name(v2r_ctx *r, const picture_copy *c)
{
    copy8(r, rd32(r, c->name_found), v2r_a(r, 1));
}

/* The picture's name copied into the names of its five files. */
static void picture_names(v2r_ctx *r, const picture_copy *c)
{
    for (size_t i = 0; i < sizeof c->ipl / sizeof c->ipl[0]; ++i) {
        v2r_set_a(r, 1, c->ipl[i]);
        picture_name(r, c);
    }
}

/* The file named at name looked for; true when found. */
static bool open_named(v2r_ctx *r, const picture_copy *c, uint32_t name)
{
    wr32(r, c->fs->name, name);
    fs_open_of(r, c->fs);
    return rd16(r, c->fs->index) != 0xFFFF;
}

/* The file found read to buffer. */
static void read_to(v2r_ctx *r, const picture_copy *c, uint32_t buffer)
{
    wr32(r, c->fs->buffer, buffer);
    fs_read_file_of(r, c->fs);
}

/*
 * A picture kept in text VRAM (kind 4): its dots and palette placed after
 * the last one kept, in a zone of 64 KiB (the next zone when it does not
 * fit, from $E10000 to $E8FFFF), and noted in the list.
 */
static void keep_picture(v2r_ctx *r, const picture_copy *c)
{
    const uint32_t size = rd32(r, c->fs->size);
    uint32_t sectors = size / 0x400u;
    uint32_t d0;
    uint32_t d1;
    uint32_t d2;
    uint32_t entry;

    if (size % 0x400u != 0) {
        ++sectors;
    }
    d1 = (sectors & 0xFFFFu) << 10; /* the dots, in whole sectors */
    d2 = d1 + 0x400u;               /* and the palette */
    d0 = rd32(r, c->kept_free) + d2;
    if (d0 >= rd32(r, c->kept_zone_end)) {
        d0 = rd32(r, c->kept_zone) + 0x20000u;
        if (d0 == 0xE90000u) {
            d0 = 0xE10000u;
        }
        wr32(r, c->kept_zone, d0);
        wr32(r, c->kept_free, d0);
        wr32(r, c->kept_zone_end, d0 + 0x10000u);
        d0 += d2;
    }
    wr32(r, c->packed_at, rd32(r, c->kept_free));
    wr32(r, c->palette_at, rd32(r, c->kept_free) + d1);
    wr32(r, c->kept_free, d0);
    d0 = (uint32_t)rd16(r, c->kept_count) * 10u;
    entry = c->kept_list + (uint32_t)(int32_t)(int16_t)(uint16_t)d0;
    wr32(r, entry, rd32(r, c->packed_at));
    wr32(r, entry + 4u, rd32(r, c->palette_at));
    wr32(r, c->kept_end, entry + 8u);
    wr16(r, entry + 8u, 0);
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 1, d1);
    v2r_set_d(r, 2, d2);
    v2r_set_a(r, 0, entry + 10u);
}

/* The palette read (.XPA or .XSP), then copied into the palette kept. */
static void load_palette(v2r_ctx *r, const picture_copy *c)
{
    uint32_t block = 0;
    uint32_t words;
    uint32_t from;
    uint32_t to;

    if (open_named(r, c, c->ipl[3])) {
        wr16(r, c->palette_kind, 0);
        read_to(r, c, rd32(r, c->palette_at));
    } else if (open_named(r, c, c->ipl[4])) {
        wr16(r, c->palette_kind, 1);
        read_to(r, c, rd32(r, c->palette_at));
    } else {
        if (rd16(r, c->picture_kind) == 4) {
            v2r_set_a(r, 0, rd32(r, c->kept_end));
            wr16(r, v2r_a(r, 0), 0xFF);
        }
        return;
    }
    v2r_set_d(r, 1, 0);
    if (rd16(r, c->colour_blocks) != 0) {
        /* A block of 16 colours, the next of 2 to 15. */
        wr16(r, c->colour_block, (uint16_t)(rd16(r, c->colour_block) + 1u));
        if (rd16(r, c->colour_block) == 0x10) {
            wr16(r, c->colour_block, 2);
        }
        block = rd16(r, c->colour_block);
        if (block != 0) {
            block <<= 5;
        }
        words = 0x10;
    } else {
        words = 0x100;
    }
    from = rd32(r, c->palette_at);
    to = c->palette_copy + block;
    for (uint32_t i = 0; i < words; ++i) {
        wr16(r, to + 2u * i, rd16(r, from + 2u * i));
    }
    v2r_set_d(r, 0, 0);
    v2r_set_d(r, 1, block);
    v2r_set_a(r, 0, from + 2u * words);
    v2r_set_a(r, 1, to + 2u * words);
}

/*
 * The files of the picture read: its dots (unless the palette alone is
 * asked for), from drive B, else from its directory DATA, else drive A's,
 * then its palette. picture_failed set when the dots are nowhere. (It goes
 * back to its first instruction to try again: probes only.)
 */
static void load_picture_files(v2r_ctx *r, const picture_copy *c)
{
    for (;;) {
        if (rd16(r, c->palette_only) == 0) {
            wr16(r, c->dots_kind, 0);
            if (open_named(r, c, c->ipl[0])) {
                if (rd16(r, c->picture_kind) == 4) {
                    keep_picture(r, c);
                }
                read_to(r, c, rd32(r, c->packed_at));
            } else if (open_named(r, c, c->ipl[1])) {
                wr16(r, c->dots_kind, 1);
                read_to(r, c, c->dots);
            } else if (open_named(r, c, c->ipl[2])) {
                wr16(r, c->dots_kind, 2);
                read_to(r, c, c->dots);
            } else {
                /* Elsewhere: drive B again, its DATA, drive A's DATA, the DATA in use. */
                const uint16_t tries = rd16(r, c->drive_tries);

                if (tries > 3) {
                    v2r_set_d16(r, 0, (uint16_t)(tries - 3u));
                    wr16(r, c->picture_failed, 0xFF);
                    return;
                }
                v2r_set_d16(r, 0, 0);
                if (tries == 0 || tries == 1) {
                    fs_drive_b_of(r, c->fs);
                } else if (tries == 2) {
                    v2r_set_a(r, 0, c->fs->drive_a);
                    fs_drive_a_of(r, c->fs);
                }
                if (tries != 0) {
                    wr32(r, c->fs->name, c->subdirectory);
                    if (tries == 2 || tries == 3) {
                        v2r_set_a(r, 0, c->fs->read_subdirectory);
                    }
                    v2r_call(r, c->fs->read_subdirectory);
                }
                wr16(r, c->drive_tries, (uint16_t)(tries + 1u));
                continue;
            }
        }
        load_palette(r, c);
        return;
    }
}

/* Where the picture is drawn: its place in the page (Y halved for the kinds of a byte a dot). */
static uint32_t picture_address(v2r_ctx *r, const picture_copy *c, bool half_y)
{
    uint32_t y = rd16(r, c->picture_y);
    uint32_t at;

    if (half_y) {
        y = (uint16_t)y >> 1;
    }
    at = y * 0x400u + (uint32_t)rd16(r, c->picture_x) * 2u + rd32(r, c->page);
    wr32(r, c->draw_at, 0);
    wr32(r, c->draw_at, at);
    v2r_set_d(r, 0, (uint32_t)rd16(r, c->picture_x) * 2u);
    v2r_set_d(r, 1, at);
    return at;
}

/* A byte a dot: each byte into the low byte of a word (its high byte that of D3 as it is). */
static void draw_bytes(v2r_ctx *r, const picture_copy *c)
{
    const uint32_t at = picture_address(r, c, true);
    uint32_t line = at;
    uint32_t dots;
    uint32_t width;
    uint16_t lines;
    uint32_t to = at;
    uint32_t d3;

    v2r_call(r, c->super_enter);
    width = (uint16_t)(rd16(r, c->width) - 1u);
    lines = (uint16_t)(rd16(r, c->height2) >> 1);
    dots = rd32(r, c->dots_at);
    d3 = v2r_d(r, 3);
    do {
        to = line;
        for (uint32_t x = 0; x <= width; ++x) {
            d3 = (d3 & 0xFFFFFF00u) | rd8(r, dots++);
            wr16(r, to, (uint16_t)d3);
            to += 2u;
        }
        line += 0x400u;
    } while (--lines != 0);
    v2r_set_d(r, 0, width);
    v2r_set_d(r, 1, width);
    v2r_set_d(r, 2, 0);
    v2r_set_d(r, 3, d3);
    v2r_set_a(r, 1, line);
    v2r_set_a(r, 2, line);
    v2r_set_a(r, 4, dots);
    wr32(r, c->dots_at, v2r_a(r, 0)); /* A0, not the dots read: left as it was */
    v2r_call(r, c->super_leave);
}

/* A nibble a dot, high nibble first, plus the colour block's 16 times; each line drawn twice. */
static void draw_nibbles(v2r_ctx *r, const picture_copy *c)
{
    const uint32_t at = picture_address(r, c, false);
    uint32_t line = at;
    uint32_t dots;
    uint32_t width;
    uint16_t lines;
    uint32_t d3 = 0;
    uint32_t d4;
    uint32_t d5;

    v2r_call(r, c->super_enter);
    width = rd16(r, c->width);
    lines = (uint16_t)(rd16(r, c->height2) >> 1);
    dots = rd32(r, c->dots_at);
    d4 = v2r_d(r, 4);
    d5 = v2r_d(r, 5);
    d3 = v2r_d(r, 3);
    do {
        uint32_t to = line;

        for (uint32_t x = 0; x < (width >> 1); ++x) {
            const uint8_t byte = rd8(r, dots++);

            d4 = (d4 & 0xFFFF0000u) | (uint32_t)(byte >> 4);
            if (rd16(r, c->colour_blocks) != 0) {
                d5 = (low_word(d5, rd16(r, c->colour_block))) << 4;
                d4 = low_word(d4, d4 + d5);
            }
            wr16(r, to, (uint16_t)d4);
            d3 = (d3 & 0xFFFF0000u) | (uint32_t)(byte & 0xFu);
            if (rd16(r, c->colour_blocks) != 0) {
                d3 = low_word(d3, d3 + d5);
            }
            wr16(r, to + 2u, (uint16_t)d3);
            to += 4u;
        }
        for (uint32_t i = 0; i < (width >> 1); ++i) {
            wr32(r, line + 0x400u + 4u * i, rd32(r, line + 4u * i));
        }
        v2r_set_a(r, 3, line + 0x400u + 4u * (width >> 1));
        line += 0x800u;
    } while (--lines != 0);
    v2r_set_d(r, 0, width);
    v2r_set_d(r, 1, width);
    v2r_set_d(r, 2, 0);
    v2r_set_d(r, 3, d3);
    v2r_set_d(r, 4, d4);
    v2r_set_d(r, 5, d5);
    v2r_set_a(r, 1, line);
    v2r_set_a(r, 2, line);
    v2r_set_a(r, 4, dots);
    wr32(r, c->dots_at, v2r_a(r, 0));
    v2r_call(r, c->super_leave);
}

/*
 * One step of a picture drawn in eight (every eighth line, a line of dots
 * for two lines of the page): nibbles of 0 left as they are unless
 * draw_zeros.
 */
static void draw_step(v2r_ctx *r, const picture_copy *c)
{
    const uint32_t width = rd16(r, c->width);
    uint32_t d1 = low_word(v2r_d(r, 1), width);
    uint16_t lines = (uint16_t)(rd16(r, c->height2) >> 1 >> 3);
    uint32_t dots = rd32(r, c->dots_at) + (((uint32_t)rd16(r, c->draw_step) * (uint16_t)d1) >> 1);
    uint32_t line = rd32(r, c->draw_at) + (uint32_t)rd16(r, c->draw_step) * 0x800u;
    uint32_t d3 = 0;
    uint32_t d4 = v2r_d(r, 4);
    uint32_t d5 = v2r_d(r, 5);
    const bool zeros = rd16(r, c->draw_zeros) != 0;

    do {
        uint32_t to = line;
        const uint16_t pairs = (uint16_t)((uint16_t)d1 >> 1);

        for (uint32_t x = 0; x < pairs; ++x) {
            d3 = (d3 & 0xFFFFFF00u) | rd8(r, dots++);
            d4 = (d4 & 0xFFFF0000u) | (uint32_t)((uint8_t)d3 >> 4);
            if ((uint16_t)d4 == 0 && !zeros) {
                to += 2u;
            } else {
                d5 = low_word(d5, rd16(r, c->colour_block)) << 4;
                d4 = low_word(d4, d4 + d5);
                wr16(r, to, (uint16_t)d4);
                to += 2u;
            }
            d3 = low_word(d3, d3 & 0xFu);
            if ((uint16_t)d3 == 0 && !zeros) {
                to += 2u;
            } else {
                d3 = low_word(d3, d3 + d5);
                wr16(r, to, (uint16_t)d3);
                to += 2u;
            }
        }
        for (uint32_t i = 0; i < pairs; ++i) {
            wr32(r, line + 0x400u + 4u * i, rd32(r, line + 4u * i));
        }
        v2r_set_a(r, 3, line + 0x400u + 4u * pairs);
        dots += (uint32_t)(rd16(r, c->width) >> 1) * 7u;
        line += 0x4000u;
    } while (--lines != 0);
    v2r_set_d(r, 0, d1);
    v2r_set_d(r, 1, d1);
    v2r_set_d(r, 2, 0);
    v2r_set_d(r, 3, (uint32_t)(rd16(r, c->width) >> 1) * 7u);
    v2r_set_d(r, 4, d4);
    v2r_set_d(r, 5, d5);
    v2r_set_a(r, 1, line);
    v2r_set_a(r, 2, line);
    v2r_set_a(r, 4, dots);
}

/* The picture drawn in eight steps (after a fade). */
static void draw_in_steps(v2r_ctx *r, const picture_copy *c)
{
    picture_address(r, c, false);
    v2r_call(r, c->super_enter);
    wr16(r, c->draw_step, 0);
    do {
        draw_step(r, c);
        wr16(r, c->draw_step, (uint16_t)(rd16(r, c->draw_step) + 1u));
    } while (rd16(r, c->draw_step) != 8);
    v2r_call(r, c->super_leave);
}

/* Bytes made words, from the end (A0 the bytes, to A1 the same place): the dots of .X68. */
static void expand_dots(v2r_ctx *r, const picture_copy *c)
{
    uint32_t from = v2r_a(r, 0);
    uint32_t to = from;
    uint32_t count = (uint32_t)rd16(r, c->width) * rd16(r, c->height2);
    uint32_t d2 = v2r_d(r, 2);
    uint32_t d3 = v2r_d(r, 3);

    v2r_set_d(r, 1, low_word(v2r_d(r, 1), rd16(r, c->height2)));
    from += count;
    to += count * 2u;
    v2r_set_d(r, 0, count * 2u);
    for (uint32_t n = count >> 1; n != 0; --n) {
        from -= 2u;
        d2 = low_word(d2, rd16(r, from));
        d3 = low_word(d3, d2);
        d2 = low_word(d2, d2 & 0xFFu);
        to -= 2u;
        wr16(r, to, (uint16_t)d2);
        d2 = low_word(d2, (uint16_t)d3 >> 8);
        to -= 2u;
        wr16(r, to, (uint16_t)d2);
    }
    v2r_set_a(r, 0, from);
    v2r_set_a(r, 1, to);
    v2r_set_d(r, 2, d2);
    v2r_set_d(r, 3, d3);
    v2r_set_d(r, 4, 0);
}

/* The runs of words of .X68 unpacked: $01nn copies nn words, $02nn repeats the next nn times. */
static void unpack_runs(v2r_ctx *r, const picture_copy *c)
{
    uint32_t from = rd32(r, c->dots_at);
    uint32_t to = c->dots_expanded;
    uint32_t d0 = low_word(v2r_d(r, 0), rd16(r, c->width));
    uint32_t d1 = low_word(v2r_d(r, 1), rd16(r, c->height2));
    uint32_t d2 = v2r_d(r, 2);
    uint32_t left;

    d0 = (uint32_t)(uint16_t)d0 * (uint16_t)d1;
    left = d0;
    for (;;) {
        d0 = low_word(d0, rd16(r, from));
        from += 2u;
        d1 = d0;
        d0 = low_word(d0, d0 & 0xFF00u);
        if ((uint16_t)d0 == 0x100) {
            d0 = low_word(d1, d1 & 0xFFu);
            do {
                wr16(r, to, rd16(r, from));
                to += 2u;
                from += 2u;
                if (--left == 0) {
                    goto done;
                }
                d0 = low_word(d0, d0 - 1u);
            } while ((uint16_t)d0 != 0);
        } else if ((uint16_t)d0 == 0x200) {
            d0 = low_word(d1, d1 & 0xFFu);
            d2 = low_word(d2, rd16(r, from));
            from += 2u;
            do {
                wr16(r, to, (uint16_t)d2);
                to += 2u;
                if (--left == 0) {
                    goto done;
                }
                d0 = low_word(d0, d0 - 1u);
            } while ((uint16_t)d0 != 0);
        } else {
            break;
        }
    }
done:
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 1, d1);
    v2r_set_d(r, 2, d2);
    v2r_set_d(r, 3, left);
    v2r_set_a(r, 0, from);
    v2r_set_a(r, 1, to);
}

/*
 * The picture's dots drawn: unpacked (.A68), as they are (.XGD) or unpacked
 * by runs (.X68); for a picture kept in text VRAM (kind 5), its dots and
 * palette taken from the list. D0 its height, doubled. (stack: the stack
 * pointer it starts with, for the opening's decoder.)
 */
static void draw_picture(v2r_ctx *r, const picture_copy *c, uint32_t stack)
{
    uint16_t kind;

    wr32(r, c->unpack_from, c->dots_expanded);
    if (rd16(r, c->picture_kind) == 5) {
        uint32_t entry;
        uint32_t palette;

        v2r_set_a(r, 0, c->super_enter);
        v2r_call(r, c->super_enter);
        v2r_set_d(r, 0, (uint32_t)rd16(r, c->kept_count) * 10u);
        entry = c->kept_list + (uint32_t)(int32_t)(int16_t)(uint16_t)v2r_d(r, 0);
        wr32(r, c->unpack_from, rd32(r, entry));
        palette = rd32(r, entry + 4u);
        v2r_set_a(r, 0, entry + 8u);
        v2r_set_a(r, 1, palette);
        if (rd16(r, entry + 8u) == 0) {
            for (uint32_t i = 0; i < 0xFF; ++i) {
                wr16(r, c->graphic_palette_copy + 2u + 2u * i, rd16(r, palette + 2u + 2u * i));
            }
            v2r_set_a(r, 0, c->graphic_palette_copy + 2u + 2u * 0xFF);
            v2r_set_a(r, 1, palette + 2u + 2u * 0xFF);
            v2r_set_d16(r, 0, 0xFFFF);
        }
        v2r_set_a(r, 0, c->super_leave);
        v2r_call(r, c->super_leave);
    }
    kind = rd16(r, c->dots_kind);
    if (kind == 2) {
        /* .X68: runs unpacked, bytes made words, drawn by the translated code. */
        wr16(r, c->dots_kind, 0);
        wr32(r, c->dots_at, c->dots + 4u);
        wr16(r, c->width, rd16(r, c->dots));
        wr16(r, c->height2, rd16(r, c->dots + 2u));
        v2r_set_a(r, 0, c->dots + 4u);
        unpack_runs(r, c);
        v2r_set_a(r, 0, c->dots_expanded);
        expand_dots(r, c);
        wr32(r, c->dots_at, c->dots_expanded);
        v2r_call(r, c->draw_x68);
        v2r_set_d16(r, 0, rd16(r, c->height2));
        return;
    }
    if (kind == 1) {
        wr16(r, c->dots_kind, 0);
    } else {
        if (kind > 2) {
            wr16(r, c->dots_kind,
                 (uint16_t)(kind - 2u)); /* counted down twice, as by the routine */
        }
        wr16(r, c->unpack_flag, 0xFF);
        v2r_call(r, c->super_enter);
        c->unpack(r, c, stack - 4u);
        v2r_call(r, c->super_leave);
    }
    /* The size, little-endian, then the dots. */
    {
        uint32_t width;
        uint32_t height;

        wr32(r, c->dots_at, c->dots + 4u);
        width = rd8(r, c->dots) + ((uint32_t)rd8(r, c->dots + 1u) << 8);
        wr16(r, c->width, (uint16_t)width);
        height = rd8(r, c->dots + 2u) + ((uint32_t)rd8(r, c->dots + 3u) << 8);
        height <<= 1;
        wr16(r, c->height2, (uint16_t)height);
        v2r_set_d(r, 0, height);
        v2r_set_d(r, 1, (uint32_t)rd8(r, c->dots + 3u) << 8);
        v2r_set_a(r, 0, rd32(r, c->dots_at));
    }
    if (rd16(r, c->fade) != 0) {
        wr16(r, c->fade_steps, 8);
        do {
            v2r_call(r, c->gjiwa_step);
            wr16(r, c->fade_steps, (uint16_t)(rd16(r, c->fade_steps) - 1u));
        } while (rd16(r, c->fade_steps) != 0);
        draw_in_steps(r, c);
    } else if (rd16(r, c->picture_kind) == 3 || rd16(r, c->picture_kind) == 5) {
        draw_bytes(r, c);
    } else {
        draw_nibbles(r, c);
    }
    v2r_set_d16(r, 0, rd16(r, c->height2));
}

/* A picture: its files read (unless kind 2 or 5), its palette set, its dots drawn (kinds 2, 3,
 * 5). */
static void load_picture(v2r_ctx *r, const picture_copy *c, uint32_t stack)
{
    const uint16_t kind = rd16(r, c->picture_kind);

    if (kind == 2) {
        draw_picture(r, c, stack - 4u);
        return;
    }
    if (kind == 5) {
        wr16(r, c->dots_kind, 0);
        draw_picture(r, c, stack - 4u);
        return;
    }
    picture_names(r, c);
    wr16(r, c->picture_failed, 0);
    wr16(r, c->drive_tries, 0);
    wr32(r, c->packed_at, c->dots_expanded);
    wr32(r, c->palette_at, c->palette_area);
    v2r_set_a(r, 0, c->super_enter);
    v2r_call(r, c->super_enter);
    load_picture_files(r, c);
    v2r_set_a(r, 0, c->super_leave);
    v2r_call(r, c->super_leave);
    if (rd16(r, c->picture_failed) != 0) {
        return;
    }
    v2r_call(r, c->palette_from_table);
    if (rd16(r, c->palette_only) != 0) {
        return;
    }
    if (rd16(r, c->picture_kind) == 1 || rd16(r, c->picture_kind) == 4) {
        return;
    }
    draw_picture(r, c, stack - 4u);
}

/* ---------------------------------------------------------------------------------------------
 * The copies
 */

static const picture_copy k_val1 = {
    .fs = &v2_fs_val1,
    .unpack = unpack_val1,
    .names_name = 0x090D9C,
    .names_buffer = 0x09CF78,
    .name_found = V_NAME_FOUND,
    .page = 0x08DD78,
    .picture_kind = 0x0913F8,
    .palette_only = 0x091BD4,
    .picture_failed = 0x0916C2,
    .drive_tries = 0x0916B2,
    .dots_kind = 0x091836,
    .palette_kind = 0x091838,
    .packed_at = 0x09FB60,
    .palette_at = 0x09FB64,
    .kept_end = 0x09FB68,
    .unpack_from = 0x09FB70,
    .unpack_flag = 0x09FB74,
    .picture_x = 0x08C454,
    .picture_y = 0x08C456,
    .width = 0x08C450,
    .height2 = 0x08C452,
    .dots_at = 0x08CC9C,
    .fade = 0x091BD2,
    .fade_steps = 0x091834,
    .draw_step = 0x091B0A,
    .draw_zeros = 0x091B12,
    .draw_at = 0x091AB2,
    .colour_blocks = 0x0916CC,
    .colour_block = 0x0916CE,
    .palette_copy = 0x09C0B2,
    .graphic_palette_copy = 0x09BE72,
    .kept_list = 0x09F390,
    .kept_free = 0x09F38A,
    .kept_count = 0x09F38E,
    .kept_zone = 0x0916C4,
    .kept_zone_end = 0x0916C8,
    .dots = 0x0D5A6E,
    .dots_expanded = 0x0F3A6E,
    .palette_area = 0x0CA26C,
    .ipl = {0x09192E, 0x09193C, 0x09194A, 0x091958, 0x091966},
    .subdirectory = 0x0916B4,
    .super_enter = SUPER_ENTER,
    .super_leave = SUPER_LEAVE,
    .palette_from_table = PALETTE_FROM_TABLE,
    .gjiwa_step = GJIWA_STEP,
    .draw_x68 = 0x08DCE4,
};

static const picture_copy k_glang = {
    .fs = &v2_fs_glang,
    .unpack = unpack_glang,
    .names_name = 0x047164,
    .names_buffer = 0x04B1CC,
    .name_found = 0x047D54,
    .page = 0x0448D8,
    .picture_kind = 0x0477D8,
    .palette_only = 0x047FB4,
    .picture_failed = 0x047AA2,
    .drive_tries = 0x047A92,
    .dots_kind = 0x047C16,
    .palette_kind = 0x047C18,
    .packed_at = 0x04E5B4,
    .palette_at = 0x04E5B8,
    .kept_end = 0x04E5BC,
    .unpack_from = 0x0481B2,
    .unpack_flag = 0x0481BA,
    .picture_x = 0x042FD4,
    .picture_y = 0x042FD6,
    .width = 0x042FD0,
    .height2 = 0x042FD2,
    .dots_at = 0x04381C,
    .fade = 0x047FB2,
    .fade_steps = 0x047C14,
    .draw_step = 0x047EEA,
    .draw_zeros = 0x047EF2,
    .draw_at = 0x047E92,
    .colour_blocks = 0x047AAC,
    .colour_block = 0x047AAE,
    .palette_copy = 0x04ABB2,
    .graphic_palette_copy = 0x04A972,
    .kept_list = 0x04DDE4,
    .kept_free = 0x04DDDE,
    .kept_count = 0x04DDE2,
    .kept_zone = 0x047AA4,
    .kept_zone_end = 0x047AA8,
    .dots = 0x0BE9F0,
    .dots_expanded = 0x0DC9F0,
    .palette_area = 0x05D1BA,
    .ipl = {0x047D0E, 0x047D1C, 0x047D2A, 0x047D38, 0x047D46},
    .subdirectory = 0x047A94,
    .super_enter = 0x042E2E,
    .super_leave = 0x042E44,
    .palette_from_table = 0x044924,
    .gjiwa_step = 0x044A14,
    .draw_x68 = 0x044844,
};

/* Picture V_FILE_NUMBER drawn into page $C80000, at the place of its number modulo 5. */
static void load_picture_by_number(v2r_ctx *r)
{
    uint32_t d0;
    uint32_t place;

    wr32(r, k_val1.page, 0xC80000);
    wr32(r, V_NAMES_AT, NAMES);
    wr32(r, V_NAME_TO, NAME);
    wr32(r, V_NAME_FOUND, NAME);
    wr16(r, V_NUMBER_SOUGHT, rd16(r, V_FILE_NUMBER));
    find_name(r);
    wr16(r, k_val1.picture_kind, 3);
    wr16(r, k_val1.palette_only, 0);
    d0 = (uint16_t)(rd16(r, V_FILE_NUMBER) % 5u);
    d0 = (uint16_t)((uint16_t)(d0 - 1u) * 4u);
    v2r_set_d(r, 0, d0);
    place = PICTURE_PLACES + (uint32_t)(int32_t)(int16_t)(uint16_t)d0;
    wr16(r, k_val1.picture_x, rd16(r, place));
    wr16(r, k_val1.picture_y, rd16(r, place + 2u));
    v2r_set_a(r, 0, place + 4u);
    for (;;) {
        load_picture(r, &k_val1, v2r_a(r, 7) - 4u);
        if (rd16(r, k_val1.picture_failed) == 0) {
            return;
        }
        fs_check_disk(r);
    }
}

/* ---------------------------------------------------------------------------------------------
 * The routines
 */

#define AS_ROUTINE(name)                                                                           \
    static void name##_routine(v2r_ctx *r)                                                         \
    {                                                                                              \
        name(r, v2r_data(r));                                                                      \
    }

/* The same for the routines told their stack pointer at entry (that of the call). */
#define AT_STACK(name)                                                                             \
    static void name##_routine(v2r_ctx *r)                                                         \
    {                                                                                              \
        name(r, v2r_data(r), v2r_a(r, 7));                                                         \
    }

AS_ROUTINE(load_names)
AT_STACK(load_picture)
AS_ROUTINE(load_picture_files)
AT_STACK(draw_picture)
AS_ROUTINE(expand_dots)
AS_ROUTINE(unpack_runs)
AS_ROUTINE(picture_names)
AS_ROUTINE(picture_name)
AS_ROUTINE(draw_nibbles)
AS_ROUTINE(draw_bytes)
AS_ROUTINE(draw_in_steps)
AS_ROUTINE(draw_step)
AT_STACK(unpack_glang)

/* A routine of both copies: its entry in each, its rewrite and name. */
typedef struct picture_routine {
    uint32_t val1, glang;
    void (*run)(v2r_ctx *r);
    const char *name;
} picture_routine;

#define R(val1, glang, fn) {val1, glang, fn##_routine, #fn}

/* Not attached: the loop on the files (load_picture_files), compared in its callers. */
static const picture_routine k_routines[] = {
    R(0x090D70, 0x047138, load_names),   R(0x091374, 0x047754, load_picture),
    R(0x0916D0, 0x047AB0, draw_picture), R(0x09183A, 0x047C1A, expand_dots),
    R(0x09186A, 0x047C4A, unpack_runs),  R(0x0918F8, 0x047CD8, picture_names),
    R(0x091922, 0x047D02, picture_name), R(0x091978, 0x047D58, draw_nibbles),
    R(0x091A36, 0x047E16, draw_bytes),   R(0x091AB6, 0x047E96, draw_in_steps),
    R(0x091B14, 0x047EF4, draw_step),
};

#define S(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

/* VAL1's own (files by number), and the opening's decoder. */
static const v2r_routine k_own[] = {
    S(0x090F26, load_picture_by_number),
    S(0x091016, load_file),
    S(0x0910B8, find_name),
    S(0x091C0E, unpack_picture),
    {"GLANG", 0x047FEE, unpack_glang_routine, "unpack_glang", &k_glang, 0, false, 0, false, false},
    {"GLANG", 0x0480E8, unpack_glang_header, "unpack_glang_header", NULL, 0, false, 0, false,
     false},
};

size_t v2_file_loading_routines(v2r_routine *out)
{
    static const struct {
        const char *module;
        const picture_copy *copy;
    } copies[] = {{"VAL1", &k_val1}, {"GLANG", &k_glang}};
    const size_t own = sizeof k_own / sizeof k_own[0];
    size_t n = 0;

    for (size_t c = 0; c < sizeof copies / sizeof copies[0]; ++c) {
        for (size_t i = 0; i < sizeof k_routines / sizeof k_routines[0]; ++i) {
            if (out != NULL) {
                const v2r_routine routine = {copies[c].module,
                                             c == 0 ? k_routines[i].val1 : k_routines[i].glang,
                                             k_routines[i].run,
                                             k_routines[i].name,
                                             copies[c].copy,
                                             0,
                                             false,
                                             0,
                                             false, false};

                out[n] = routine;
            }
            ++n;
        }
    }
    for (size_t i = 0; i < own; ++i) {
        if (out != NULL) {
            out[n] = k_own[i];
        }
        ++n;
    }
    return n;
}

/* The loops that go back to their first instruction to try again: compared by probes only. */
const v2r_routine v2_file_loading_probes[] = {
    S(0x091076, read_named),
    {"VAL1", 0x0913FC, load_picture_files_routine, "load_picture_files", &k_val1, 0, false, 0,
     false, false},
    {"GLANG", 0x0477DC, load_picture_files_routine, "load_picture_files", &k_glang, 0, false, 0,
     false, false},
};

const size_t v2_file_loading_probes_count =
    sizeof v2_file_loading_probes / sizeof v2_file_loading_probes[0];
