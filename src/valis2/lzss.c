/*
 * The game's LZSS decoder: .A68 files (programs, pictures, stage data) and
 * the data packed the same way. Every program that loads packed data carries
 * a copy: VBOOT (for GLANG), VAL1 (two: one for the overlays, one for the
 * stage data), SND_XDRV, the act overlays, MMODE and ENDING.
 *
 * The packed data: the packed size and the unpacked size (4 bytes each,
 * big-endian), then groups of a flag byte and eight items, the flags taken
 * from bit 0 up: 1 is a literal byte, 0 a reference to the window in two
 * bytes, the low byte of a 12-bit window position, then its high nibble in
 * bits 4-7 and the length minus three in bits 0-3. Every byte produced also
 * goes into the window, a ring of 4 KiB written from $FEE on.
 *
 * The window does not start empty: its first $FEE bytes hold a pattern (see
 * write_pattern) so that the encoder could refer to runs of a byte from the
 * start; the last $12 keep whatever they held. The copies differ in where
 * that happens:
 *  - VBOOT and VAL1's overlay loader keep the window in text VRAM and write
 *    the pattern into it at each call;
 *  - the others keep the pattern in a template written once (at the start of
 *    the program; for VAL1's stage data, again whenever a flag word is
 *    negative), the window lying right after it; each call copies the
 *    template's $FEE bytes into the window, so its last bytes are those the
 *    previous call left.
 * Two decoder bodies exist: a plain one, and an unrolled one with a copy loop
 * per length (VAL1's second copy, ACT5, ENDING). They produce the same bytes.
 *
 * As the game does it, the end of the output is only tested after a whole
 * group of eight items: the last group is always decoded in full, and may
 * write past the unpacked size.
 */
#include "valis2/routines.h"

/* Where one copy works (listing addresses). */
typedef struct lzss_copy {
    uint32_t window;  /* the 4 KiB ring the decoder works in */
    uint32_t pattern; /* where the pattern is written: the window, or the template before it */
    uint32_t stale;   /* word whose sign bit asks for the template again, 0 when there is none */
    unsigned cost;    /* cycles per access of its body (v2r_access_cost): plain 21, unrolled 15 */
} lzss_copy;

enum { PLAIN_BODY = 21, UNROLLED_BODY = 15 };

enum {
    WINDOW_SIZE = 0x1000,
    WINDOW_START = 0xFEE, /* first position written, and size of the pattern */
    MIN_LENGTH = 3,
    HEADER_SIZE = 8
};

/*
 * The pattern: each byte value 13 times (0 first), the 256 values up, then
 * down, 128 zeros and 110 spaces: $FEE bytes.
 */
static void write_pattern(v2r_ctx *r, uint32_t at)
{
    for (unsigned value = 0; value < 256; ++value) {
        for (unsigned k = 0; k < 13; ++k) {
            v2r_wr8(r, at++, (uint8_t)value);
        }
    }
    for (unsigned value = 0; value < 256; ++value) {
        v2r_wr8(r, at++, (uint8_t)value);
    }
    for (unsigned value = 256; value-- > 0;) {
        v2r_wr8(r, at++, (uint8_t)value);
    }
    for (unsigned k = 0; k < 128; ++k) {
        v2r_wr8(r, at++, 0);
    }
    for (unsigned k = 0; k < 110; ++k) {
        v2r_wr8(r, at++, ' ');
    }
}

static bool template_stale(v2r_ctx *r, const lzss_copy *copy)
{
    return copy->stale != 0 && (v2r_rd16(r, v2r_address(r, copy->stale)) & 0x8000u) != 0;
}

static void make_pattern(v2r_ctx *r, const lzss_copy *copy)
{
    write_pattern(r, v2r_address(r, copy->pattern));
    if (copy->stale != 0) {
        v2r_wr16(r, v2r_address(r, copy->stale), 0);
    }
}

/* The template's pattern into the window; returns where the copy stopped. */
static uint32_t template_to_window(v2r_ctx *r, const lzss_copy *copy)
{
    const uint32_t from = v2r_address(r, copy->pattern);
    const uint32_t to = v2r_address(r, copy->window);

    for (uint32_t i = 0; i < WINDOW_START; ++i) {
        v2r_wr8(r, to + i, v2r_rd8(r, from + i));
    }
    return from + WINDOW_START;
}

/* Routine: writes the pattern (a template marks itself fresh). Registers unchanged. */
static void fill_window(v2r_ctx *r)
{
    make_pattern(r, v2r_data(r));
}

/* Routine: copies the template into the window. Left behind: A0 past the template's pattern. */
static void copy_template(v2r_ctx *r)
{
    v2r_set_a(r, 0, template_to_window(r, v2r_data(r)));
}

static uint32_t read_be32(v2r_ctx *r, uint32_t at)
{
    uint32_t value = 0;

    for (unsigned i = 0; i < 4; ++i) {
        value = value << 8 | v2r_rd8(r, at + i);
    }
    return value;
}

/*
 * Unpacks.
 * In:  A1 = the packed data (header first), A2 = where the bytes go.
 * Out: D0 = the unpacked size; the other registers are kept.
 */
void lzss_unpack(v2r_ctx *r, const lzss_copy *copy)
{
    const uint32_t window = v2r_address(r, copy->window);
    uint32_t in = v2r_a(r, 1);
    uint32_t out = v2r_a(r, 2);
    unsigned position = WINDOW_START;
    uint32_t unpacked;
    uint32_t end;
    const unsigned cost = v2r_access_cost(r, copy->cost);

    if (copy->window == copy->pattern) {
        write_pattern(r, window);
    } else {
        if (template_stale(r, copy)) {
            make_pattern(r, copy);
        }
        template_to_window(r, copy);
    }
    unpacked = read_be32(r, in + 4);
    end = out + unpacked;
    in += HEADER_SIZE;
    do {
        unsigned flags = v2r_rd8(r, in++);

        for (unsigned item = 0; item < 8; ++item, flags >>= 1) {
            if (flags & 1u) {
                const uint8_t literal = v2r_rd8(r, in++);

                v2r_wr8(r, out++, literal);
                v2r_wr8(r, window + position, literal);
                position = (position + 1) % WINDOW_SIZE;
            } else {
                const uint8_t high = v2r_rd8(r, in + 1);
                const uint8_t low = v2r_rd8(r, in);
                unsigned from = (unsigned)(high >> 4) << 8 | low;
                unsigned length = (high & 15u) + MIN_LENGTH;

                in += 2;
                while (length-- > 0) {
                    const uint8_t byte = v2r_rd8(r, window + from);

                    from = (from + 1) % WINDOW_SIZE;
                    v2r_wr8(r, out++, byte);
                    v2r_wr8(r, window + position, byte);
                    position = (position + 1) % WINDOW_SIZE;
                }
            }
        }
    } while (out < end);
    v2r_set_d(r, 0, unpacked);
    v2r_access_cost(r, cost);
}

/* Routine: unpacks (lzss_unpack). */
static void unpack(v2r_ctx *r)
{
    lzss_unpack(r, v2r_data(r));
}

/* ---------------------------------------------------------------------------------------------
 * The copies
 */

static const lzss_copy k_vboot = {0xE70000, 0xE70000, 0, PLAIN_BODY};
static const lzss_copy k_val1_overlays = {0xE70000, 0xE70000, 0, PLAIN_BODY};
static const lzss_copy k_val1 = {0x0CBA6C, 0x0CAA6C, 0x0975C8, UNROLLED_BODY};
const lzss_copy v2_lzss_snd_xdrv = {0x935756, 0x934756, 0, PLAIN_BODY};
const lzss_copy v2_lzss_act3 = {0x012D8E, 0x011D8E, 0, PLAIN_BODY};
const lzss_copy v2_lzss_act4 = {0x0138D2, 0x0128D2, 0, PLAIN_BODY};
const lzss_copy v2_lzss_act5 = {0x01D21E, 0x01C21E, 0, UNROLLED_BODY};
static const lzss_copy k_mmode = {0x00E734, 0x00D734, 0, PLAIN_BODY};
const lzss_copy v2_lzss_ending = {0x019B22, 0x018B22, 0, UNROLLED_BODY};

#define FILL(module, entry, copy)                                                                  \
    {module, entry, fill_window, "lzss_fill_window", &copy, 0, false, 0, false, false}
#define COPY(module, entry, copy)                                                                  \
    {module, entry, copy_template, "lzss_copy_template", &copy, 0, false, 0, false, false}
/* The biggest files (pictures of the ending) take more than 2 s of emulated time to unpack. */
enum { UNPACK_BUDGET = 100000000 };

#define UNPACK(module, entry, copy)                                                                \
    {module, entry, unpack, "lzss_unpack", &copy, 0, false, UNPACK_BUDGET, false, false}

const v2r_routine v2_valis2_lzss[] = {
    FILL("VBOOT", 0x800112, k_vboot),
    UNPACK("VBOOT", 0x80014E, k_vboot),
    FILL("VAL1", 0x08F082, k_val1_overlays),
    UNPACK("VAL1", 0x08F0BE, k_val1_overlays),
    FILL("VAL1", 0x09286E, k_val1),
    COPY("VAL1", 0x0972DA, k_val1),
    UNPACK("VAL1", 0x0928B0, k_val1),
    FILL("SND_XDRV", 0x90157A, v2_lzss_snd_xdrv),
    COPY("SND_XDRV", 0x901852, v2_lzss_snd_xdrv),
    UNPACK("SND_XDRV", 0x9015B6, v2_lzss_snd_xdrv),
    FILL("ACT3", 0x00B270, v2_lzss_act3),
    COPY("ACT3", 0x00B548, v2_lzss_act3),
    UNPACK("ACT3", 0x00B2AC, v2_lzss_act3),
    FILL("ACT4", 0x00BAB8, v2_lzss_act4),
    COPY("ACT4", 0x00BD90, v2_lzss_act4),
    UNPACK("ACT4", 0x00BAF4, v2_lzss_act4),
    FILL("ACT5", 0x010BC2, v2_lzss_act5),
    COPY("ACT5", 0x01563A, v2_lzss_act5),
    UNPACK("ACT5", 0x010BFE, v2_lzss_act5),
    FILL("MMODE", 0x008936, k_mmode),
    COPY("MMODE", 0x008C0E, k_mmode),
    UNPACK("MMODE", 0x008972, k_mmode),
    FILL("ENDING", 0x009F6C, v2_lzss_ending),
    COPY("ENDING", 0x00E9E4, v2_lzss_ending),
    UNPACK("ENDING", 0x009FA8, v2_lzss_ending),
};

const size_t v2_valis2_lzss_count = sizeof v2_valis2_lzss / sizeof v2_valis2_lzss[0];
