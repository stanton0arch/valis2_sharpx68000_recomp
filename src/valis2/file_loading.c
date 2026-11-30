/*
 * Files by number, and pictures (act.h).
 *
 * The list of names (HNAME.TXT, read to NAMES at start) has a line per file:
 * its number, its name (8 characters), the disk and the drive it is on, and
 * a letter (P: a picture whose name is kept). To load file n, the reader
 * finds the line of n (V_FILE_NUMBER), makes the name with the extension the
 * caller gives (V_FILE_EXTENSION: 3 characters and the attribute) and reads
 * it to V_FILE_ADDRESS; when it is not on the disk in the drive, the right
 * disk is asked for, and it is read again.
 *
 * A picture is a set of files of the same name: the dots (.A68 packed with
 * LZSS, .XGD unpacked, .X68 packed by runs of words) and the palette (.XPA,
 * 256 colours, or .XSP, 16), from the drive B or, failing that, its directory
 * DATA or those of drive A. The dots start with the width and the height
 * (little-endian words), then a byte or a nibble a dot; they are drawn into
 * the graphic page (V_PAGE) at a place of the picture's own. The kind of the
 * picture (V_PICTURE_KIND) says what to do: 2 draw the dots read before, 3
 * and 5 a byte a dot (5: the dots and palette kept in text VRAM before), 1
 * and 4 a nibble a dot on lines drawn twice (4: kept in text VRAM), 1 and 4
 * without drawing.
 */
#include "valis2/act.h"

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
    V_NAME = 0x08CA38, /* the file system's name sought, and where the file goes */
    V_BUFFER = 0x08CC78,
    V_INDEX = 0x08C838,
    V_SIZE = 0x08C83C,
    V_SAVED_NAME = 0x09EB78, /* longs: kept while the disk is changed */
    V_SAVED_BUFFER = 0x09EB7C,
    /* Pictures. */
    V_PAGE = 0x08DD78,         /* long: the graphic page drawn to */
    V_PICTURE_KIND = 0x0913F8, /* word */
    V_PALETTE_ONLY = 0x091BD4, /* word: set: the palette alone */
    V_PICTURE_FAILED = 0x0916C2,
    V_DRIVE_TRIES = 0x0916B2,  /* word: the other places tried for the dots */
    V_DOTS_KIND = 0x091836,    /* word: 0 .A68, 1 .XGD, 2 .X68 */
    V_PALETTE_KIND = 0x091838, /* word: 0 .XPA, 1 .XSP */
    V_PACKED_AT = 0x09FB60,    /* long: where the dots are read */
    V_PALETTE_AT = 0x09FB64,   /* long: where the palette is read */
    V_KEPT_END = 0x09FB68,     /* long: the end mark of the list of pictures kept */
    V_UNPACK_FROM = 0x09FB70,  /* longs: the LZSS decoder's input and output */
    V_UNPACK_TO = 0x09FB6C,
    V_UNPACK_FLAG = 0x09FB74,
    V_PICTURE_X = 0x08C454, /* words: the picture's place in the page */
    V_PICTURE_Y = 0x08C456,
    PICTURE_PLACES = 0x090FA8, /* (x, y) words by file number modulo 5, from 1 */
    V_WIDTH = 0x08C450,        /* words: the picture's width and twice its height */
    V_HEIGHT2 = 0x08C452,
    V_DOTS_AT = 0x08CC9C, /* long: the dots */
    V_FADE = 0x091BD2,    /* word: set: drawn in eight steps after a fade */
    V_FADE_STEPS = 0x091834,
    V_DRAW_STEP = 0x091B0A, /* word: the step drawn */
    V_DRAW_ZEROS = 0x091B12,
    V_DRAW_AT = 0x091AB2,       /* long: where the picture is drawn */
    V_COLOUR_BLOCKS = 0x0916CC, /* word: set: the picture takes a block of 16 colours */
    V_COLOUR_BLOCK = 0x0916CE,  /* word: which, turning from 2 to 15 */
    PALETTE_COPY = 0x09C0B2,    /* the palette kept, by blocks of 16 */
    GRAPHIC_PALETTE_COPY = 0x09BE72,
    KEPT_LIST = 0x09F390,   /* pictures kept: dots and palette addresses, a word each */
    V_KEPT_FREE = 0x09F38A, /* long: the next free byte where they are kept */
    V_KEPT_COUNT = 0x09F38E,
    V_KEPT_ZONE = 0x0916C4, /* longs: the zone of text VRAM in use, and its end */
    V_KEPT_ZONE_END = 0x0916C8,
    DOTS = 0x0D5A6E, /* the dots unpacked */
    DOTS_EXPANDED = 0x0F3A6E,
    IPL_A68 = 0x09192E, /* the five names of a picture's files */
    IPL_XGD = 0x09193C,
    IPL_X68 = 0x09194A,
    IPL_XPA = 0x091958,
    IPL_XSP = 0x091966,
    SUBDIRECTORY = 0x0916B4,
    NAMES_NAME = 0x090D9C,
    NAMES_BUFFER = 0x09CF78,
    FILE_SYSTEM_READ_SUBDIRECTORY = 0x08C6BA,
    DRAW_X68 = 0x08DCE4 /* translated: an .X68 picture drawn */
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

/* The file V_NAME read to V_BUFFER, the right disk asked for until it is found. */
static void read_named(v2r_ctx *r)
{
    for (;;) {
        fs_open(r);
        if (rd16(r, V_INDEX) != 0xFFFF) {
            fs_read_file(r);
            return;
        }
        wr32(r, V_SAVED_NAME, rd32(r, V_NAME));
        wr32(r, V_SAVED_BUFFER, rd32(r, V_BUFFER));
        fs_check_disk(r);
        wr32(r, V_NAME, rd32(r, V_SAVED_NAME));
        wr32(r, V_BUFFER, rd32(r, V_SAVED_BUFFER));
    }
}

/* File V_FILE_NUMBER, extension V_FILE_EXTENSION, read to V_FILE_ADDRESS. */
void load_file(v2r_ctx *r)
{
    wr32(r, V_NAMES_AT, NAMES);
    wr32(r, V_NAME_TO, NAME);
    wr32(r, V_NAME_FOUND, NAME);
    wr16(r, V_NUMBER_SOUGHT, rd16(r, V_FILE_NUMBER));
    find_name(r);
    wr32(r, NAME + 8u, rd32(r, V_FILE_EXTENSION));
    wr16(r, NAME + 12u, 0);
    v2r_set_a(r, 0, NAME + 14u);
    wr32(r, V_NAME, NAME);
    wr32(r, V_BUFFER, rd32(r, V_FILE_ADDRESS));
    read_named(r);
}

/* The list of names read from drive A at start. */
static void load_names(v2r_ctx *r)
{
    fs_drive_a(r);
    wr32(r, V_NAME, NAMES_NAME);
    fs_open(r);
    if (rd16(r, V_INDEX) == 0xFFFF) {
        return;
    }
    wr32(r, V_BUFFER, NAMES_BUFFER);
    fs_read_file(r);
}

/* The picture's name copied to A1 (the name of one of its files). */
static void picture_name(v2r_ctx *r)
{
    copy8(r, rd32(r, V_NAME_FOUND), v2r_a(r, 1));
}

/* The picture's name copied into the names of its five files. */
static void picture_names(v2r_ctx *r)
{
    static const uint32_t names[] = {IPL_A68, IPL_XGD, IPL_X68, IPL_XPA, IPL_XSP};

    for (size_t i = 0; i < sizeof names / sizeof names[0]; ++i) {
        v2r_set_a(r, 1, names[i]);
        picture_name(r);
    }
}

/* The file named at name looked for; true when found. */
static bool open_named(v2r_ctx *r, uint32_t name)
{
    wr32(r, V_NAME, name);
    fs_open(r);
    return rd16(r, V_INDEX) != 0xFFFF;
}

/* The file found read to buffer. */
static void read_to(v2r_ctx *r, uint32_t buffer)
{
    wr32(r, V_BUFFER, buffer);
    fs_read_file(r);
}

/*
 * A picture kept in text VRAM (kind 4): its dots and palette placed after
 * the last one kept, in a zone of 64 KiB (the next zone when it does not
 * fit, from $E10000 to $E8FFFF), and noted in the list.
 */
static void keep_picture(v2r_ctx *r)
{
    const uint32_t size = rd32(r, V_SIZE);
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
    d0 = rd32(r, V_KEPT_FREE) + d2;
    if (d0 >= rd32(r, V_KEPT_ZONE_END)) {
        d0 = rd32(r, V_KEPT_ZONE) + 0x20000u;
        if (d0 == 0xE90000u) {
            d0 = 0xE10000u;
        }
        wr32(r, V_KEPT_ZONE, d0);
        wr32(r, V_KEPT_FREE, d0);
        wr32(r, V_KEPT_ZONE_END, d0 + 0x10000u);
        d0 += d2;
    }
    wr32(r, V_PACKED_AT, rd32(r, V_KEPT_FREE));
    wr32(r, V_PALETTE_AT, rd32(r, V_KEPT_FREE) + d1);
    wr32(r, V_KEPT_FREE, d0);
    d0 = (uint32_t)rd16(r, V_KEPT_COUNT) * 10u;
    entry = KEPT_LIST + (uint32_t)(int32_t)(int16_t)(uint16_t)d0;
    wr32(r, entry, rd32(r, V_PACKED_AT));
    wr32(r, entry + 4u, rd32(r, V_PALETTE_AT));
    wr32(r, V_KEPT_END, entry + 8u);
    wr16(r, entry + 8u, 0);
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 1, d1);
    v2r_set_d(r, 2, d2);
    v2r_set_a(r, 0, entry + 10u);
}

/* The palette read (.XPA or .XSP), then copied into the palette kept. */
static void load_palette(v2r_ctx *r)
{
    uint32_t block = 0;
    uint32_t words;
    uint32_t from;
    uint32_t to;

    if (open_named(r, IPL_XPA)) {
        wr16(r, V_PALETTE_KIND, 0);
        read_to(r, rd32(r, V_PALETTE_AT));
    } else if (open_named(r, IPL_XSP)) {
        wr16(r, V_PALETTE_KIND, 1);
        read_to(r, rd32(r, V_PALETTE_AT));
    } else {
        if (rd16(r, V_PICTURE_KIND) == 4) {
            v2r_set_a(r, 0, rd32(r, V_KEPT_END));
            wr16(r, v2r_a(r, 0), 0xFF);
        }
        return;
    }
    v2r_set_d(r, 1, 0);
    if (rd16(r, V_COLOUR_BLOCKS) != 0) {
        /* A block of 16 colours, the next of 2 to 15. */
        wr16(r, V_COLOUR_BLOCK, (uint16_t)(rd16(r, V_COLOUR_BLOCK) + 1u));
        if (rd16(r, V_COLOUR_BLOCK) == 0x10) {
            wr16(r, V_COLOUR_BLOCK, 2);
        }
        block = rd16(r, V_COLOUR_BLOCK);
        if (block != 0) {
            block <<= 5;
        }
        words = 0x10;
    } else {
        words = 0x100;
    }
    from = rd32(r, V_PALETTE_AT);
    to = PALETTE_COPY + block;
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
 * then its palette. V_PICTURE_FAILED set when the dots are nowhere.
 */
static void load_picture_files(v2r_ctx *r)
{
    for (;;) {
        if (rd16(r, V_PALETTE_ONLY) == 0) {
            wr16(r, V_DOTS_KIND, 0);
            if (open_named(r, IPL_A68)) {
                if (rd16(r, V_PICTURE_KIND) == 4) {
                    keep_picture(r);
                }
                read_to(r, rd32(r, V_PACKED_AT));
            } else if (open_named(r, IPL_XGD)) {
                wr16(r, V_DOTS_KIND, 1);
                read_to(r, DOTS);
            } else if (open_named(r, IPL_X68)) {
                wr16(r, V_DOTS_KIND, 2);
                read_to(r, DOTS);
            } else {
                /* Elsewhere: drive B again, its DATA, drive A's DATA, the DATA in use. */
                const uint16_t tries = rd16(r, V_DRIVE_TRIES);

                if (tries > 3) {
                    v2r_set_d16(r, 0, (uint16_t)(tries - 3u));
                    wr16(r, V_PICTURE_FAILED, 0xFF);
                    return;
                }
                v2r_set_d16(r, 0, 0);
                if (tries == 0 || tries == 1) {
                    fs_drive_b(r);
                } else if (tries == 2) {
                    v2r_set_a(r, 0, 0x08C1D6);
                    fs_drive_a(r);
                }
                if (tries != 0) {
                    wr32(r, V_NAME, SUBDIRECTORY);
                    if (tries == 2 || tries == 3) {
                        v2r_set_a(r, 0, FILE_SYSTEM_READ_SUBDIRECTORY);
                    }
                    v2r_call(r, FILE_SYSTEM_READ_SUBDIRECTORY);
                }
                wr16(r, V_DRIVE_TRIES, (uint16_t)(tries + 1u));
                continue;
            }
        }
        load_palette(r);
        return;
    }
}

/* The LZSS decoder from V_UNPACK_FROM to V_UNPACK_TO. */
void unpack_picture(v2r_ctx *r)
{
    v2r_set_a(r, 1, rd32(r, V_UNPACK_FROM));
    v2r_set_a(r, 2, rd32(r, V_UNPACK_TO));
    v2r_call(r, LZSS_UNPACK);
}

/* Where the picture is drawn: its place in the page (Y halved for the kinds of a byte a dot). */
static uint32_t picture_address(v2r_ctx *r, bool half_y)
{
    uint32_t y = rd16(r, V_PICTURE_Y);
    uint32_t at;

    if (half_y) {
        y = (uint16_t)y >> 1;
    }
    at = y * 0x400u + (uint32_t)rd16(r, V_PICTURE_X) * 2u + rd32(r, V_PAGE);
    wr32(r, V_DRAW_AT, 0);
    wr32(r, V_DRAW_AT, at);
    v2r_set_d(r, 0, (uint32_t)rd16(r, V_PICTURE_X) * 2u);
    v2r_set_d(r, 1, at);
    return at;
}

/* A byte a dot: each byte into the low byte of a word (its high byte that of D3 as it is). */
static void draw_bytes(v2r_ctx *r)
{
    const uint32_t at = picture_address(r, true);
    uint32_t line = at;
    uint32_t dots;
    uint32_t width;
    uint16_t lines;
    uint32_t to = at;
    uint32_t d3;

    v2r_call(r, SUPER_ENTER);
    width = (uint16_t)(rd16(r, V_WIDTH) - 1u);
    lines = (uint16_t)(rd16(r, V_HEIGHT2) >> 1);
    dots = rd32(r, V_DOTS_AT);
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
    wr32(r, V_DOTS_AT, v2r_a(r, 0)); /* A0, not the dots read: left as it was */
    v2r_call(r, SUPER_LEAVE);
}

/* A nibble a dot, high nibble first, plus the colour block's 16 times; each line drawn twice. */
static void draw_nibbles(v2r_ctx *r)
{
    const uint32_t at = picture_address(r, false);
    uint32_t line = at;
    uint32_t dots;
    uint32_t width;
    uint16_t lines;
    uint32_t d3 = 0;
    uint32_t d4;
    uint32_t d5;

    v2r_call(r, SUPER_ENTER);
    width = rd16(r, V_WIDTH);
    lines = (uint16_t)(rd16(r, V_HEIGHT2) >> 1);
    dots = rd32(r, V_DOTS_AT);
    d4 = v2r_d(r, 4);
    d5 = v2r_d(r, 5);
    d3 = v2r_d(r, 3);
    do {
        uint32_t to = line;

        for (uint32_t x = 0; x < (width >> 1); ++x) {
            const uint8_t byte = rd8(r, dots++);

            d4 = (d4 & 0xFFFF0000u) | (uint32_t)(byte >> 4);
            if (rd16(r, V_COLOUR_BLOCKS) != 0) {
                d5 = (low_word(d5, rd16(r, V_COLOUR_BLOCK))) << 4;
                d4 = low_word(d4, d4 + d5);
            }
            wr16(r, to, (uint16_t)d4);
            d3 = (d3 & 0xFFFF0000u) | (uint32_t)(byte & 0xFu);
            if (rd16(r, V_COLOUR_BLOCKS) != 0) {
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
    wr32(r, V_DOTS_AT, v2r_a(r, 0));
    v2r_call(r, SUPER_LEAVE);
}

/*
 * Step V_DRAW_STEP of a picture drawn in eight (every eighth line, a line of
 * dots for two lines of the page): nibbles of 0 left as they are unless
 * V_DRAW_ZEROS.
 */
static void draw_step(v2r_ctx *r)
{
    const uint32_t width = rd16(r, V_WIDTH);
    uint32_t d1 = low_word(v2r_d(r, 1), width);
    uint16_t lines = (uint16_t)(rd16(r, V_HEIGHT2) >> 1 >> 3);
    uint32_t dots = rd32(r, V_DOTS_AT) + (((uint32_t)rd16(r, V_DRAW_STEP) * (uint16_t)d1) >> 1);
    uint32_t line = rd32(r, V_DRAW_AT) + (uint32_t)rd16(r, V_DRAW_STEP) * 0x800u;
    uint32_t d3 = 0;
    uint32_t d4 = v2r_d(r, 4);
    uint32_t d5 = v2r_d(r, 5);
    const bool zeros = rd16(r, V_DRAW_ZEROS) != 0;

    do {
        uint32_t to = line;
        const uint16_t pairs = (uint16_t)((uint16_t)d1 >> 1);

        for (uint32_t x = 0; x < pairs; ++x) {
            d3 = (d3 & 0xFFFFFF00u) | rd8(r, dots++);
            d4 = (d4 & 0xFFFF0000u) | (uint32_t)((uint8_t)d3 >> 4);
            if ((uint16_t)d4 == 0 && !zeros) {
                to += 2u;
            } else {
                d5 = low_word(d5, rd16(r, V_COLOUR_BLOCK)) << 4;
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
        dots += (uint32_t)(rd16(r, V_WIDTH) >> 1) * 7u;
        line += 0x4000u;
    } while (--lines != 0);
    v2r_set_d(r, 0, d1);
    v2r_set_d(r, 1, d1);
    v2r_set_d(r, 2, 0);
    v2r_set_d(r, 3, (uint32_t)(rd16(r, V_WIDTH) >> 1) * 7u);
    v2r_set_d(r, 4, d4);
    v2r_set_d(r, 5, d5);
    v2r_set_a(r, 1, line);
    v2r_set_a(r, 2, line);
    v2r_set_a(r, 4, dots);
}

/* The picture drawn in eight steps (after a fade). */
static void draw_in_steps(v2r_ctx *r)
{
    picture_address(r, false);
    v2r_call(r, SUPER_ENTER);
    wr16(r, V_DRAW_STEP, 0);
    do {
        draw_step(r);
        wr16(r, V_DRAW_STEP, (uint16_t)(rd16(r, V_DRAW_STEP) + 1u));
    } while (rd16(r, V_DRAW_STEP) != 8);
    v2r_call(r, SUPER_LEAVE);
}

/* Bytes made words, from the end (A0 the bytes, to A1 the same place): the dots of .X68. */
static void expand_dots(v2r_ctx *r)
{
    uint32_t from = v2r_a(r, 0);
    uint32_t to = from;
    uint32_t count = (uint32_t)rd16(r, V_WIDTH) * rd16(r, V_HEIGHT2);
    uint32_t d2 = v2r_d(r, 2);
    uint32_t d3 = v2r_d(r, 3);

    v2r_set_d(r, 1, low_word(v2r_d(r, 1), rd16(r, V_HEIGHT2)));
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
static void unpack_runs(v2r_ctx *r)
{
    uint32_t from = rd32(r, V_DOTS_AT);
    uint32_t to = DOTS_EXPANDED;
    uint32_t d0 = low_word(v2r_d(r, 0), rd16(r, V_WIDTH));
    uint32_t d1 = low_word(v2r_d(r, 1), rd16(r, V_HEIGHT2));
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
 * palette taken from the list. D0 its height, doubled.
 */
static void draw_picture(v2r_ctx *r)
{
    uint16_t kind;

    wr32(r, V_UNPACK_FROM, DOTS_EXPANDED);
    if (rd16(r, V_PICTURE_KIND) == 5) {
        uint32_t entry;
        uint32_t palette;

        v2r_set_a(r, 0, SUPER_ENTER);
        v2r_call(r, SUPER_ENTER);
        v2r_set_d(r, 0, (uint32_t)rd16(r, V_KEPT_COUNT) * 10u);
        entry = KEPT_LIST + (uint32_t)(int32_t)(int16_t)(uint16_t)v2r_d(r, 0);
        wr32(r, V_UNPACK_FROM, rd32(r, entry));
        palette = rd32(r, entry + 4u);
        v2r_set_a(r, 0, entry + 8u);
        v2r_set_a(r, 1, palette);
        if (rd16(r, entry + 8u) == 0) {
            for (uint32_t i = 0; i < 0xFF; ++i) {
                wr16(r, GRAPHIC_PALETTE_COPY + 2u + 2u * i, rd16(r, palette + 2u + 2u * i));
            }
            v2r_set_a(r, 0, GRAPHIC_PALETTE_COPY + 2u + 2u * 0xFF);
            v2r_set_a(r, 1, palette + 2u + 2u * 0xFF);
            v2r_set_d16(r, 0, 0xFFFF);
        }
        v2r_set_a(r, 0, SUPER_LEAVE);
        v2r_call(r, SUPER_LEAVE);
    }
    kind = rd16(r, V_DOTS_KIND);
    if (kind == 2) {
        /* .X68: runs unpacked, bytes made words, drawn by the translated code. */
        wr16(r, V_DOTS_KIND, 0);
        wr32(r, V_DOTS_AT, DOTS + 4u);
        wr16(r, V_WIDTH, rd16(r, DOTS));
        wr16(r, V_HEIGHT2, rd16(r, DOTS + 2u));
        v2r_set_a(r, 0, DOTS + 4u);
        unpack_runs(r);
        v2r_set_a(r, 0, DOTS_EXPANDED);
        expand_dots(r);
        wr32(r, V_DOTS_AT, DOTS_EXPANDED);
        v2r_call(r, DRAW_X68);
        v2r_set_d16(r, 0, rd16(r, V_HEIGHT2));
        return;
    }
    if (kind == 1) {
        wr16(r, V_DOTS_KIND, 0);
    } else {
        if (kind > 2) {
            wr16(r, V_DOTS_KIND, (uint16_t)(kind - 2u)); /* counted down twice, as by the routine */
        }
        wr16(r, V_UNPACK_FLAG, 0xFF);
        v2r_call(r, SUPER_ENTER);
        unpack_picture(r);
        v2r_call(r, SUPER_LEAVE);
    }
    /* The size, little-endian, then the dots. */
    {
        uint32_t width;
        uint32_t height;

        wr32(r, V_DOTS_AT, DOTS + 4u);
        width = rd8(r, DOTS) + ((uint32_t)rd8(r, DOTS + 1u) << 8);
        wr16(r, V_WIDTH, (uint16_t)width);
        height = rd8(r, DOTS + 2u) + ((uint32_t)rd8(r, DOTS + 3u) << 8);
        height <<= 1;
        wr16(r, V_HEIGHT2, (uint16_t)height);
        v2r_set_d(r, 0, height);
        v2r_set_d(r, 1, (uint32_t)rd8(r, DOTS + 3u) << 8);
        v2r_set_a(r, 0, rd32(r, V_DOTS_AT));
    }
    if (rd16(r, V_FADE) != 0) {
        wr16(r, V_FADE_STEPS, 8);
        do {
            v2r_call(r, GJIWA_STEP);
            wr16(r, V_FADE_STEPS, (uint16_t)(rd16(r, V_FADE_STEPS) - 1u));
        } while (rd16(r, V_FADE_STEPS) != 0);
        draw_in_steps(r);
    } else if (rd16(r, V_PICTURE_KIND) == 3 || rd16(r, V_PICTURE_KIND) == 5) {
        draw_bytes(r);
    } else {
        draw_nibbles(r);
    }
    v2r_set_d16(r, 0, rd16(r, V_HEIGHT2));
}

/* A picture: its files read (unless kind 2 or 5), its palette set, its dots drawn (kinds 2, 3, 5).
 */
static void load_picture(v2r_ctx *r)
{
    const uint16_t kind = rd16(r, V_PICTURE_KIND);

    if (kind == 2) {
        draw_picture(r);
        return;
    }
    if (kind == 5) {
        wr16(r, V_DOTS_KIND, 0);
        draw_picture(r);
        return;
    }
    picture_names(r);
    wr16(r, V_PICTURE_FAILED, 0);
    wr16(r, V_DRIVE_TRIES, 0);
    wr32(r, V_PACKED_AT, DOTS_EXPANDED);
    wr32(r, V_PALETTE_AT, 0x0CA26C);
    v2r_set_a(r, 0, SUPER_ENTER);
    v2r_call(r, SUPER_ENTER);
    load_picture_files(r);
    v2r_set_a(r, 0, SUPER_LEAVE);
    v2r_call(r, SUPER_LEAVE);
    if (rd16(r, V_PICTURE_FAILED) != 0) {
        return;
    }
    v2r_call(r, PALETTE_FROM_TABLE);
    if (rd16(r, V_PALETTE_ONLY) != 0) {
        return;
    }
    if (rd16(r, V_PICTURE_KIND) == 1 || rd16(r, V_PICTURE_KIND) == 4) {
        return;
    }
    draw_picture(r);
}

/* Picture V_FILE_NUMBER drawn into page $C80000, at the place of its number modulo 5. */
static void load_picture_by_number(v2r_ctx *r)
{
    uint32_t d0;
    uint32_t place;

    wr32(r, V_PAGE, 0xC80000);
    wr32(r, V_NAMES_AT, NAMES);
    wr32(r, V_NAME_TO, NAME);
    wr32(r, V_NAME_FOUND, NAME);
    wr16(r, V_NUMBER_SOUGHT, rd16(r, V_FILE_NUMBER));
    find_name(r);
    wr16(r, V_PICTURE_KIND, 3);
    wr16(r, V_PALETTE_ONLY, 0);
    d0 = (uint16_t)(rd16(r, V_FILE_NUMBER) % 5u);
    d0 = (uint16_t)((uint16_t)(d0 - 1u) * 4u);
    v2r_set_d(r, 0, d0);
    place = PICTURE_PLACES + (uint32_t)(int32_t)(int16_t)(uint16_t)d0;
    wr16(r, V_PICTURE_X, rd16(r, place));
    wr16(r, V_PICTURE_Y, rd16(r, place + 2u));
    v2r_set_a(r, 0, place + 4u);
    for (;;) {
        load_picture(r);
        if (rd16(r, V_PICTURE_FAILED) == 0) {
            return;
        }
        fs_check_disk(r);
    }
}

#define S(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false}

/*
 * Not attached, compared in their callers: read_named ($091076) and
 * load_picture_files ($0913FC), which go back to their first instruction
 * to try again.
 */
const v2r_routine v2_file_loading_table[] = {
    S(0x090D70, load_names),     S(0x090F26, load_picture_by_number),
    S(0x091016, load_file),      S(0x0910B8, find_name),
    S(0x091374, load_picture),   S(0x0916D0, draw_picture),
    S(0x09183A, expand_dots),    S(0x09186A, unpack_runs),
    S(0x0918F8, picture_names),  S(0x091922, picture_name),
    S(0x091978, draw_nibbles),   S(0x091A36, draw_bytes),
    S(0x091AB6, draw_in_steps),  S(0x091B14, draw_step),
    S(0x091C0E, unpack_picture),
};

const size_t v2_file_loading_table_count =
    sizeof v2_file_loading_table / sizeof v2_file_loading_table[0];
