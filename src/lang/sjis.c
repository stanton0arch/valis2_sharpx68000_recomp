/*
 * Shift-JIS and UTF-8 conversions (see sjis.h).
 */
#include "lang/sjis.h"

#include <stdlib.h>

typedef struct sjis_pair {
    uint16_t sjis;
    uint16_t unicode;
} sjis_pair;

/* Sorted by Shift-JIS code. */
static const sjis_pair k_table[] = {
#include "lang/sjis_table.inc"
};

enum { TABLE_SIZE = sizeof k_table / sizeof k_table[0] };

/* The same pairs sorted by code point, made at the first reverse lookup. */
static sjis_pair k_by_unicode[TABLE_SIZE];
static bool k_by_unicode_ready;

static int compare_unicode(const void *a, const void *b)
{
    const sjis_pair *x = a;
    const sjis_pair *y = b;

    if (x->unicode != y->unicode) {
        return x->unicode < y->unicode ? -1 : 1;
    }
    return x->sjis < y->sjis ? -1 : (x->sjis > y->sjis ? 1 : 0);
}

uint32_t v2_sjis_double_to_unicode(uint16_t code)
{
    size_t low = 0;
    size_t high = TABLE_SIZE;

    while (low < high) {
        const size_t middle = low + (high - low) / 2;

        if (k_table[middle].sjis == code) {
            return k_table[middle].unicode;
        }
        if (k_table[middle].sjis < code) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return 0;
}

uint16_t v2_sjis_double_from_unicode(uint32_t cp)
{
    size_t low = 0;
    size_t high = TABLE_SIZE;

    if (cp > 0xFFFF) {
        return 0;
    }
    if (!k_by_unicode_ready) {
        for (size_t i = 0; i < TABLE_SIZE; ++i) {
            k_by_unicode[i] = k_table[i];
        }
        qsort(k_by_unicode, TABLE_SIZE, sizeof k_by_unicode[0], compare_unicode);
        k_by_unicode_ready = true;
    }
    /* The first pair of the code point (the lowest Shift-JIS code when two share it). */
    while (low < high) {
        const size_t middle = low + (high - low) / 2;

        if (k_by_unicode[middle].unicode < cp) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return low < TABLE_SIZE && k_by_unicode[low].unicode == cp ? k_by_unicode[low].sjis : 0;
}

static bool is_lead(uint8_t b)
{
    return (b >= 0x81 && b <= 0x9F) || (b >= 0xE0 && b <= 0xFC);
}

size_t v2_sjis_decode(const uint8_t *p, size_t size, uint32_t *cp)
{
    const uint8_t b = p[0];

    if (b < 0x80) {
        *cp = b;
        return 1;
    }
    if (b >= 0xA1 && b <= 0xDF) {
        *cp = 0xFF61u + (b - 0xA1u);
        return 1;
    }
    if (is_lead(b) && size >= 2) {
        const uint32_t u = v2_sjis_double_to_unicode((uint16_t)(b << 8 | p[1]));

        *cp = u != 0 ? u : V2_UNICODE_REPLACEMENT;
        return 2;
    }
    *cp = V2_UNICODE_REPLACEMENT;
    return 1;
}

size_t v2_sjis_encode(uint32_t cp, uint8_t out[2])
{
    uint16_t code;

    if (cp < 0x80) {
        out[0] = (uint8_t)cp;
        return 1;
    }
    if (cp >= 0xFF61 && cp <= 0xFF9F) {
        out[0] = (uint8_t)(0xA1u + (cp - 0xFF61u));
        return 1;
    }
    code = v2_sjis_double_from_unicode(cp);
    if (code == 0) {
        return 0;
    }
    out[0] = (uint8_t)(code >> 8);
    out[1] = (uint8_t)code;
    return 2;
}

size_t v2_utf8_decode(const char *p, size_t size, uint32_t *cp)
{
    const uint8_t b = (uint8_t)p[0];
    size_t length;
    uint32_t value;

    if (b < 0x80) {
        *cp = b;
        return 1;
    }
    if (b >= 0xC2 && b <= 0xDF) {
        length = 2;
        value = b & 0x1Fu;
    } else if (b >= 0xE0 && b <= 0xEF) {
        length = 3;
        value = b & 0x0Fu;
    } else if (b >= 0xF0 && b <= 0xF4) {
        length = 4;
        value = b & 0x07u;
    } else {
        *cp = V2_UNICODE_REPLACEMENT;
        return 1;
    }
    if (size < length) {
        *cp = V2_UNICODE_REPLACEMENT;
        return 1;
    }
    for (size_t i = 1; i < length; ++i) {
        const uint8_t c = (uint8_t)p[i];

        if ((c & 0xC0u) != 0x80u) {
            *cp = V2_UNICODE_REPLACEMENT;
            return 1;
        }
        value = value << 6 | (c & 0x3Fu);
    }
    /* Overlong forms, surrogates and values past U+10FFFF are malformed. */
    if ((length == 3 && value < 0x800) || (length == 4 && (value < 0x10000 || value > 0x10FFFF)) ||
        (value >= 0xD800 && value <= 0xDFFF)) {
        *cp = V2_UNICODE_REPLACEMENT;
        return 1;
    }
    *cp = value;
    return length;
}

size_t v2_utf8_encode(uint32_t cp, char out[4])
{
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0u | cp >> 6);
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0u | cp >> 12);
        out[1] = (char)(0x80u | (cp >> 6 & 0x3Fu));
        out[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3;
    }
    out[0] = (char)(0xF0u | cp >> 18);
    out[1] = (char)(0x80u | (cp >> 12 & 0x3Fu));
    out[2] = (char)(0x80u | (cp >> 6 & 0x3Fu));
    out[3] = (char)(0x80u | (cp & 0x3Fu));
    return 4;
}

uint32_t v2_full_width(uint32_t cp)
{
    switch (cp) {
    case ' ':
        return 0x3000;
    case '\'':
        return 0x2019;
    case '"':
        return 0x201D;
    default:
        return cp > 0x20 && cp < 0x7F ? 0xFF01u + (cp - 0x21u) : cp;
    }
}

uint32_t v2_half_width(uint32_t cp)
{
    switch (cp) {
    case 0x3000:
        return ' ';
    case 0x2019:
        return '\'';
    case 0x201D:
        return '"';
    default:
        return cp >= 0xFF01 && cp <= 0xFF5E && cp != 0xFF02 && cp != 0xFF07 ? 0x21u + (cp - 0xFF01u)
                                                                            : cp;
    }
}
