/*
 * Shift-JIS text helpers for the extraction tool.
 */
#include "extract/sjis.h"

#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <iconv.h>
#endif

#define REPLACEMENT_CHARACTER 0xFFFDu
#define SHIFT_JIS_CODE_PAGE 932u
#define END_OF_FILE_MARK 0x1Au

static bool is_lead(unsigned b)
{
    return (b >= 0x81 && b <= 0x9F) || (b >= 0xE0 && b <= 0xFC);
}

static bool is_trail(unsigned b)
{
    return (b >= 0x40 && b <= 0x7E) || (b >= 0x80 && b <= 0xFC);
}

static bool is_half_width_kana(unsigned b)
{
    return b >= 0xA1 && b <= 0xDF;
}

/*
 * X68000 extension, found in the game's files: 0x80 followed by a half-width
 * katakana code stands for the matching half-width hiragana. Unicode has no
 * half-width hiragana, so the ordinary hiragana is produced. The table covers
 * the codes 0xA6-0xDF; 0xA1-0xA5 are punctuation and stay as they are.
 */
#define X68K_HIRAGANA_PREFIX 0x80u
static const uint16_t k_hiragana[] = {
    0x3092, 0x3041, 0x3043, 0x3045, 0x3047, 0x3049, 0x3083, 0x3085, /* A6-AD */
    0x3087, 0x3063, 0x30FC, 0x3042, 0x3044, 0x3046, 0x3048, 0x304A, /* AE-B5 */
    0x304B, 0x304D, 0x304F, 0x3051, 0x3053, 0x3055, 0x3057, 0x3059, /* B6-BD */
    0x305B, 0x305D, 0x305F, 0x3061, 0x3064, 0x3066, 0x3068, 0x306A, /* BE-C5 */
    0x306B, 0x306C, 0x306D, 0x306E, 0x306F, 0x3072, 0x3075, 0x3078, /* C6-CD */
    0x307B, 0x307E, 0x307F, 0x3080, 0x3081, 0x3082, 0x3084, 0x3086, /* CE-D5 */
    0x3088, 0x3089, 0x308A, 0x308B, 0x308C, 0x308D, 0x308F, 0x3093, /* D6-DD */
    0x309B, 0x309C,                                                 /* DE-DF */
};
_Static_assert(sizeof k_hiragana / sizeof k_hiragana[0] == 0xDF - 0xA6 + 1,
               "one hiragana per half-width katakana code");

static bool is_x68k_hiragana(const uint8_t *data, size_t size, size_t i)
{
    return data[i] == X68K_HIRAGANA_PREFIX && i + 1 < size && is_half_width_kana(data[i + 1]);
}

static uint32_t x68k_hiragana(unsigned code)
{
    return (code < 0xA6) ? 0xFF61u + (code - 0xA1u) : k_hiragana[code - 0xA6];
}

/* Code point of a double-byte character, or false when the host tables do not map it. */
static bool decode_pair(uint8_t lead, uint8_t trail, uint32_t *code_point)
{
#if defined(_WIN32)
    const char bytes[2] = {(char)lead, (char)trail};
    wchar_t wide[2];

    if (MultiByteToWideChar(SHIFT_JIS_CODE_PAGE, MB_ERR_INVALID_CHARS, bytes, 2, wide, 2) != 1) {
        return false;
    }
    *code_point = wide[0];
    return true;
#else
    static iconv_t converter = (iconv_t)-1;
    static bool opened = false;
    char in[2] = {(char)lead, (char)trail};
    unsigned char out[8];
    char *in_cursor = in;
    char *out_cursor = (char *)out;
    size_t in_left = sizeof in;
    size_t out_left = sizeof out;

    if (!opened) {
        converter = iconv_open("UTF-32BE", "CP932");
        opened = true;
    }
    if (converter == (iconv_t)-1) {
        return false;
    }
    iconv(converter, NULL, NULL, NULL, NULL);
    if (iconv(converter, &in_cursor, &in_left, &out_cursor, &out_left) == (size_t)-1 ||
        in_left != 0 || sizeof out - out_left != 4) {
        return false;
    }
    *code_point = (uint32_t)out[0] << 24 | (uint32_t)out[1] << 16 | (uint32_t)out[2] << 8 | out[3];
    return true;
#endif
}

static size_t put_utf8(uint8_t *out, uint32_t cp)
{
    if (cp < 0x80u) {
        out[0] = (uint8_t)cp;
        return 1;
    }
    if (cp < 0x800u) {
        out[0] = (uint8_t)(0xC0u | cp >> 6);
        out[1] = (uint8_t)(0x80u | (cp & 0x3Fu));
        return 2;
    }
    if (cp < 0x10000u) {
        out[0] = (uint8_t)(0xE0u | cp >> 12);
        out[1] = (uint8_t)(0x80u | (cp >> 6 & 0x3Fu));
        out[2] = (uint8_t)(0x80u | (cp & 0x3Fu));
        return 3;
    }
    out[0] = (uint8_t)(0xF0u | cp >> 18);
    out[1] = (uint8_t)(0x80u | (cp >> 12 & 0x3Fu));
    out[2] = (uint8_t)(0x80u | (cp >> 6 & 0x3Fu));
    out[3] = (uint8_t)(0x80u | (cp & 0x3Fu));
    return 4;
}

void sjis_analyze(const uint8_t *data, size_t size, sjis_text_info *info)
{
    memset(info, 0, sizeof *info);
    info->eof_marker = size > 0 && data[size - 1] == END_OF_FILE_MARK;
    for (size_t i = 0; i < size;) {
        const unsigned b = data[i];

        if (b < 0x80) {
            if (b == 0) {
                ++info->nuls;
            } else if (b == '\n') {
                ++info->lines;
            } else if ((b < 0x20 && b != '\t' && b != '\r' && b != '\f' &&
                        !(b == END_OF_FILE_MARK && i + 1 == size)) ||
                       b == 0x7F) {
                ++info->controls;
            }
            ++info->characters;
            ++i;
        } else if (is_half_width_kana(b)) {
            ++info->characters;
            ++i;
        } else if ((is_lead(b) && i + 1 < size && is_trail(data[i + 1])) ||
                   is_x68k_hiragana(data, size, i)) {
            ++info->characters;
            ++info->double_byte;
            i += 2;
        } else {
            ++info->invalid;
            ++i;
        }
    }
}

bool sjis_looks_like_text(const uint8_t *data, size_t size, sjis_text_info *info)
{
    sjis_analyze(data, size, info);
    if (size == 0 || info->nuls > 0) {
        return false;
    }
    /* At most one stray byte in 200: tolerates damaged or edited files, rejects binaries. */
    if (info->invalid * 200 > size || info->controls * 200 > size) {
        return false;
    }
    return info->lines > 0 || size < 128;
}

bool sjis_to_utf8(const uint8_t *data, size_t size, bool drop_eof, uint8_t **out, size_t *out_size,
                  size_t *replaced)
{
    uint8_t *buffer;
    size_t n = 0;
    size_t bad = 0;

    *out = NULL;
    *out_size = 0;
    if (replaced != NULL) {
        *replaced = 0;
    }
    if (drop_eof && size > 0 && data[size - 1] == END_OF_FILE_MARK) {
        --size;
    }
    /* Every input byte yields at most three output bytes. */
    buffer = malloc(size * 3 + 1);
    if (buffer == NULL) {
        return false;
    }
    for (size_t i = 0; i < size;) {
        const unsigned b = data[i];
        uint32_t cp;

        if (b < 0x80) {
            buffer[n++] = (uint8_t)b;
            ++i;
        } else if (is_half_width_kana(b)) {
            n += put_utf8(buffer + n, 0xFF61u + (b - 0xA1u));
            ++i;
        } else if (is_x68k_hiragana(data, size, i)) {
            n += put_utf8(buffer + n, x68k_hiragana(data[i + 1]));
            i += 2;
        } else if (is_lead(b) && i + 1 < size && is_trail(data[i + 1])) {
            if (!decode_pair((uint8_t)b, data[i + 1], &cp)) {
                cp = REPLACEMENT_CHARACTER;
                ++bad;
            }
            n += put_utf8(buffer + n, cp);
            i += 2;
        } else {
            n += put_utf8(buffer + n, REPLACEMENT_CHARACTER);
            ++bad;
            ++i;
        }
    }
    *out = buffer;
    *out_size = n;
    if (replaced != NULL) {
        *replaced = bad;
    }
    return true;
}

/* Copies a UTF-8 string, cutting it at a character boundary when it does not fit. */
static void copy_utf8(char *out, size_t capacity, const uint8_t *text, size_t length)
{
    if (capacity == 0) {
        return;
    }
    if (length >= capacity) {
        length = capacity - 1;
        while (length > 0 && (text[length] & 0xC0u) == 0x80u) {
            --length;
        }
    }
    memcpy(out, text, length);
    out[length] = '\0';
}

/* Converts a raw name, replacing a lost first byte with `lost`. */
static void convert_name(const char *raw, bool deleted, char lost, char *out, size_t capacity)
{
    const size_t length = strlen(raw);
    uint8_t *source = malloc(length + 1);
    uint8_t *utf8 = NULL;
    size_t utf8_size = 0;

    if (capacity > 0) {
        out[0] = '\0';
    }
    if (source == NULL) {
        return;
    }
    memcpy(source, raw, length + 1);
    if (deleted && length > 0 && source[0] == 0xE5) {
        source[0] = (uint8_t)lost;
    }
    if (sjis_to_utf8(source, length, false, &utf8, &utf8_size, NULL)) {
        copy_utf8(out, capacity, utf8, utf8_size);
    }
    free(utf8);
    free(source);
}

void sjis_display_name(const char *raw, bool deleted, char *out, size_t capacity)
{
    convert_name(raw, deleted, '?', out, capacity);
}

static bool is_reserved_device_name(const char *name)
{
    static const char *const reserved[] = {"CON", "PRN", "AUX", "NUL"};
    size_t base = 0;
    char upper[8];

    while (name[base] != '\0' && name[base] != '.') {
        ++base;
    }
    if (base < 3 || base > 4) {
        return false;
    }
    for (size_t i = 0; i < base; ++i) {
        const char c = name[i];

        upper[i] = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
    }
    upper[base] = '\0';
    for (size_t i = 0; i < sizeof reserved / sizeof reserved[0]; ++i) {
        if (strcmp(upper, reserved[i]) == 0) {
            return true;
        }
    }
    return base == 4 && (memcmp(upper, "COM", 3) == 0 || memcmp(upper, "LPT", 3) == 0) &&
           upper[3] >= '1' && upper[3] <= '9';
}

void sjis_host_name(const char *raw, bool deleted, char *out, size_t capacity)
{
    char name[256];
    char cleaned[256];
    size_t n = 0;
    size_t length;

    convert_name(raw, deleted, '_', name, sizeof name);
    for (size_t i = 0; name[i] != '\0' && n + 1 < sizeof cleaned;) {
        const unsigned char c = (unsigned char)name[i];

        /* U+FFFD (EF BF BD) marks a byte that could not be converted. */
        if (c == 0xEF && (unsigned char)name[i + 1] == 0xBF && (unsigned char)name[i + 2] == 0xBD) {
            cleaned[n++] = '_';
            i += 3;
        } else if (c < 0x20 || strchr("<>:\"/\\|?*", c) != NULL) {
            cleaned[n++] = '_';
            ++i;
        } else {
            cleaned[n++] = (char)c;
            ++i;
        }
    }
    cleaned[n] = '\0';
    length = n;
    /* Windows drops trailing dots and spaces. */
    for (size_t i = length; i > 0 && (cleaned[i - 1] == '.' || cleaned[i - 1] == ' '); --i) {
        cleaned[i - 1] = '_';
    }
    if (length == 0) {
        copy_utf8(out, capacity, (const uint8_t *)"_", 1);
    } else if (is_reserved_device_name(cleaned)) {
        char prefixed[260];

        prefixed[0] = '_';
        memcpy(prefixed + 1, cleaned, length + 1);
        copy_utf8(out, capacity, (const uint8_t *)prefixed, length + 1);
    } else {
        copy_utf8(out, capacity, (const uint8_t *)cleaned, length);
    }
}
