/*
 * The characters of a language with no code in the game's set (see glyphs.h).
 */
#include "lang/glyphs.h"

#include <string.h>

/* The codes of the half-width dialogue, given in this order. */
static const uint16_t k_codes[V2_GLYPH_CODES] = {0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14,
                                                 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B,
                                                 0x1C, 0x1D, 0x1E, 0x1F, 0x0C, 0x7F};

/* The codes of the console, given in this order. */
static const uint16_t k_console_codes[V2_GLYPH_CONSOLE_CODES] = {
    0xF0, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8,
    0xF9, 0xFA, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF, 0x80, 0xA0};

/* The full-width codes, from the Cyrillic letters of JIS X 0208 row 7 (Shift-JIS). */
static uint16_t g_full_codes[V2_GLYPH_FULL_CODES];

typedef struct pool {
    const uint16_t *codes;
    size_t capacity;
    uint32_t code_points[V2_GLYPH_FULL_CODES];
    size_t count;
} pool;

static pool g_dialogue = {k_codes, V2_GLYPH_CODES, {0}, 0};
static pool g_console = {k_console_codes, V2_GLYPH_CONSOLE_CODES, {0}, 0};
static pool g_full = {g_full_codes, V2_GLYPH_FULL_CODES, {0}, 0};

/* Capital letters $8440-$8460, small ones $8470-$847E and $8480-$8491 ($847F is no code). */
static void full_codes(void)
{
    size_t n = 0;

    for (uint16_t code = 0x8440; code <= 0x8460; ++code) {
        g_full_codes[n++] = code;
    }
    for (uint16_t code = 0x8470; code <= 0x8491; ++code) {
        if (code != 0x847F) {
            g_full_codes[n++] = code;
        }
    }
}

static void pool_reset(pool *p)
{
    memset(p->code_points, 0, sizeof p->code_points);
    p->count = 0;
}

static uint16_t pool_code(pool *p, uint32_t cp)
{
    for (size_t i = 0; i < p->count; ++i) {
        if (p->code_points[i] == cp) {
            return p->codes[i];
        }
    }
    if (p->count == p->capacity || cp < 0x80) {
        return 0;
    }
    p->code_points[p->count] = cp;
    return p->codes[p->count++];
}

static bool pool_in_use(const pool *p, uint16_t code)
{
    for (size_t i = 0; i < p->count; ++i) {
        if (p->codes[i] == code) {
            return true;
        }
    }
    return false;
}

void v2_glyphs_reset(void)
{
    if (g_full_codes[0] == 0) {
        full_codes();
    }
    pool_reset(&g_dialogue);
    pool_reset(&g_console);
    pool_reset(&g_full);
}

uint8_t v2_glyph_code(uint32_t cp)
{
    return (uint8_t)pool_code(&g_dialogue, cp);
}

bool v2_glyph_in_use(uint8_t code)
{
    return pool_in_use(&g_dialogue, code);
}

size_t v2_glyphs_used(uint32_t *code_points, uint8_t *codes, size_t capacity)
{
    size_t n = 0;

    for (; n < g_dialogue.count && n < capacity; ++n) {
        code_points[n] = g_dialogue.code_points[n];
        codes[n] = (uint8_t)g_dialogue.codes[n];
    }
    return n;
}

uint8_t v2_glyph_console_code(uint32_t cp)
{
    return (uint8_t)pool_code(&g_console, cp);
}

bool v2_glyph_console_in_use(uint8_t code)
{
    return pool_in_use(&g_console, code);
}

size_t v2_glyphs_console_used(uint32_t *code_points, uint8_t *codes, size_t capacity)
{
    size_t n = 0;

    for (; n < g_console.count && n < capacity; ++n) {
        code_points[n] = g_console.code_points[n];
        codes[n] = (uint8_t)g_console.codes[n];
    }
    return n;
}

uint16_t v2_glyph_full_code(uint32_t cp)
{
    if (g_full_codes[0] == 0) {
        full_codes();
    }
    return pool_code(&g_full, cp);
}

size_t v2_glyphs_full_used(uint32_t *code_points, uint16_t *codes, size_t capacity)
{
    size_t n = 0;

    for (; n < g_full.count && n < capacity; ++n) {
        code_points[n] = g_full.code_points[n];
        codes[n] = g_full.codes[n];
    }
    return n;
}
