/*
 * The characters of a language with no code in the game's set (see glyphs.h).
 */
#include "lang/glyphs.h"

#include <string.h>

/* The codes given, in this order. */
static const uint8_t k_codes[V2_GLYPH_CODES] = {0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14,
                                                0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B,
                                                0x1C, 0x1D, 0x1E, 0x1F, 0x0C, 0x7F};

static uint32_t g_code_points[V2_GLYPH_CODES];
static size_t g_count;

void v2_glyphs_reset(void)
{
    memset(g_code_points, 0, sizeof g_code_points);
    g_count = 0;
}

uint8_t v2_glyph_code(uint32_t cp)
{
    for (size_t i = 0; i < g_count; ++i) {
        if (g_code_points[i] == cp) {
            return k_codes[i];
        }
    }
    if (g_count == V2_GLYPH_CODES || cp < 0x80) {
        return 0;
    }
    g_code_points[g_count] = cp;
    return k_codes[g_count++];
}

bool v2_glyph_in_use(uint8_t code)
{
    for (size_t i = 0; i < g_count; ++i) {
        if (k_codes[i] == code) {
            return true;
        }
    }
    return false;
}

size_t v2_glyphs_used(uint32_t *code_points, uint8_t *codes, size_t capacity)
{
    size_t n = 0;

    for (; n < g_count && n < capacity; ++n) {
        code_points[n] = g_code_points[n];
        codes[n] = k_codes[n];
    }
    return n;
}
