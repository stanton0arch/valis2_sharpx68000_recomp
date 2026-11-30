/*
 * The display services of VAL1: copies to and from the sprite patterns (PCG,
 * see display.h).
 *
 * The pattern memory holds 256 patterns of 16x16 pixels, 128 bytes each, a
 * pixel a nibble, in four quarters of 8x8 (top left, bottom left, top right,
 * bottom right). VAL1 keeps a copy of it in main memory, fills it from that
 * copy or from text VRAM (where Yuko's patterns are kept), and makes
 * patterns from blocks drawn in text form, a character per pixel ($D0 +
 * colour).
 */
#include "valis2/display.h"
#include "valis2/routines.h"

enum {
    PATTERN_SIZE = 0x80,
    PCG_SIZE = 0x8000,
    PCG_DYNAMIC = PCG + 36 * PATTERN_SIZE, /* the patterns VAL1 refills, from 36 on */
    DYNAMIC_SIZE = 0x4E00,                 /* bytes from there to the end of the memory */
    YUKO_PATTERNS = 0xE51000,              /* in text VRAM, plane 2 */
    YUKO_WORDS = 0x2401,
    BLOCK_LINE = 0x100 /* bytes per line of a block in text form */
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return v2r_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    v2r_wr16(r, address, value);
}

/* The address of a pattern, as the routines make it (a word shifted, added sign-extended). */
static uint32_t pattern_address(uint16_t pattern)
{
    return PCG + (uint32_t)(int32_t)(int16_t)(uint16_t)(pattern << 7);
}

/* Yuko's patterns (from text VRAM) copied to patterns 36 on. Leaves D0.w = $FFFF, D1.w = $1200. */
static void pcg_from_text(v2r_ctx *r)
{
    const uint32_t to = pattern_address(36);

    for (uint32_t i = 0; i < YUKO_WORDS; ++i) {
        wr16(r, to + 2u * i, rd16(r, YUKO_PATTERNS + 2u * i));
    }
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_d16(r, 1, 36u << 7);
    v2r_set_a(r, 0, YUKO_PATTERNS + 2u * YUKO_WORDS);
    v2r_set_a(r, 1, to + 2u * YUKO_WORDS);
}

/* Pattern 0 cleared. Leaves D0.w = $FFFF, A0 past it. */
static void pcg_clear_pattern(v2r_ctx *r)
{
    for (unsigned i = 0; i < PATTERN_SIZE / 2; ++i) {
        wr16(r, PCG + 2u * i, 0);
    }
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_a(r, 0, PCG + PATTERN_SIZE);
}

/*
 * A quarter of a pattern (8 lines of 2 words, at A0) from an 8x8 block in
 * text form at A1: each pixel a character, its colour in the low nibble of
 * the character minus $D0. Leaves the registers as the routine does.
 */
static void pcg_block_quarter(v2r_ctx *r)
{
    uint32_t to = v2r_a(r, 0);
    uint32_t line = v2r_a(r, 1);
    uint32_t at = line;
    uint32_t d0 = v2r_d(r, 0);
    uint16_t word = 0;
    uint8_t first = (uint8_t)v2r_d(r, 3);

    for (unsigned y = 0; y < 8; ++y) {
        at = line;
        for (unsigned w = 0; w < 2; ++w) {
            uint8_t byte = 0;

            for (unsigned b = 0; b < 2; ++b) {
                uint8_t high = (uint8_t)((uint8_t)(v2r_rd8(r, at++) - 0xD0u) & 0x0Fu);
                uint8_t low = (uint8_t)((uint8_t)(v2r_rd8(r, at++) - 0xD0u) & 0x0Fu);

                byte = (uint8_t)(high << 4 | low);
                d0 = (d0 & 0xFFFFFF00u) | low;
                if (b == 0) {
                    first = byte;
                }
            }
            word = (uint16_t)(first << 8 | byte);
            wr16(r, to, word);
            to += 2;
        }
        line += BLOCK_LINE;
    }
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 2, word);
    v2r_set_d16(r, 3, (uint16_t)(first << 8));
    v2r_set_d16(r, 4, 0xFFFF);
    v2r_set_d16(r, 5, 0xFFFF);
    v2r_set_d16(r, 6, 0xFFFF);
    v2r_set_a(r, 0, to);
    v2r_set_a(r, 1, line);
    v2r_set_a(r, 2, at);
}

/* A pattern (number in pcg_pattern) from a 16x16 block in text form (pcg_source), by quarters. */
static void pcg_block(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);
    static const uint32_t quarters[4] = {0, 8 * BLOCK_LINE, 8, 8 * BLOCK_LINE + 8};
    const uint16_t pattern = rd16(r, d->pcg_pattern);

    v2r_set_d16(r, 0, (uint16_t)(pattern << 7));
    v2r_set_a(r, 0, pattern_address(pattern));
    for (unsigned q = 0; q < 4; ++q) {
        v2r_set_a(r, 1, v2r_rd32(r, d->pcg_source) + quarters[q]);
        pcg_block_quarter(r);
    }
}

/*
 * D0 bytes copied (copy) or cleared, from pattern 36 on; what goes past the
 * end of the pattern memory goes on at pattern 0, the count kept in a
 * variable meanwhile (a count left there before also goes on). The copy
 * reads VAL1's copy of the pattern memory. Leaves D0 = 0, A0, A1 past.
 */
static void pcg_fill(v2r_ctx *r, bool copy)
{
    const display_library *d = v2r_data(r);
    uint32_t count = v2r_d(r, 0);
    uint32_t from = d->pcg_saved;
    uint32_t to = PCG_DYNAMIC;

    if (count >= DYNAMIC_SIZE) {
        v2r_wr32(r, d->pcg_left, count - DYNAMIC_SIZE);
        count = DYNAMIC_SIZE;
    }
    count >>= 1;
    for (;;) {
        do {
            wr16(r, to, copy ? rd16(r, from) : 0);
            from += copy ? 2u : 0u;
            to += 2;
        } while (--count != 0);
        if (v2r_rd32(r, d->pcg_left) == 0) {
            break;
        }
        count = v2r_rd32(r, d->pcg_left) >> 1;
        to = PCG;
        v2r_wr32(r, d->pcg_left, 0);
    }
    v2r_set_d(r, 0, 0);
    v2r_set_a(r, 0, copy ? from : d->pcg_saved);
    v2r_set_a(r, 1, to);
}

static void pcg_copy(v2r_ctx *r)
{
    pcg_fill(r, true);
}

static void pcg_clear(v2r_ctx *r)
{
    pcg_fill(r, false);
}

/* The whole pattern memory saved in main memory. Leaves D0.w = $FFFF, A0 and A1 past. */
static void pcg_save(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);

    for (uint32_t i = 0; i < PCG_SIZE; i += 4) {
        v2r_wr32(r, d->pcg_saved + i, v2r_rd32(r, PCG + i));
    }
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_a(r, 0, PCG + PCG_SIZE);
    v2r_set_a(r, 1, d->pcg_saved + PCG_SIZE);
}

#define CODE(field) offsetof(display_code, field)

const display_routine v2_display_pcg[] = {
    {CODE(pcg_from_text), pcg_from_text, "display_pcg_from_text", 0, false},
    {CODE(pcg_clear_pattern), pcg_clear_pattern, "display_pcg_clear_pattern", 0, false},
    {CODE(pcg_block), pcg_block, "display_pcg_block", 0, false},
    {CODE(pcg_block_quarter), pcg_block_quarter, "display_pcg_block_quarter", 0, false},
    {CODE(pcg_copy), pcg_copy, "display_pcg_copy", 0, false},
    {CODE(pcg_clear), pcg_clear, "display_pcg_clear", 0, false},
    {CODE(pcg_save), pcg_save, "display_pcg_save", 0, false},
};

const size_t v2_display_pcg_count = sizeof v2_display_pcg / sizeof v2_display_pcg[0];
