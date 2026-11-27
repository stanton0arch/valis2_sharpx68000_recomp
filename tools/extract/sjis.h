/*
 * Shift-JIS text helpers for the extraction tool.
 *
 * Human68k file names and the game's scripts are Shift-JIS. Single bytes are
 * ASCII (0x00-0x7F) or half-width katakana (0xA1-0xDF); a lead byte
 * (0x81-0x9F, 0xE0-0xFC) followed by a trail byte (0x40-0x7E, 0x80-0xFC)
 * forms a double-byte character. Double-byte characters are converted with the
 * host's Shift-JIS (code page 932) tables. The X68000 also writes half-width
 * hiragana as 0x80 followed by the matching half-width katakana code.
 */
#ifndef V2_TOOLS_EXTRACT_SJIS_H
#define V2_TOOLS_EXTRACT_SJIS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct sjis_text_info {
    size_t characters;
    size_t double_byte; /* double-byte characters */
    size_t invalid;     /* bytes that start no valid character */
    size_t controls;    /* control bytes other than tab, LF, CR, form feed and a final 0x1A */
    size_t nuls;
    size_t lines;    /* line feeds */
    bool eof_marker; /* the text ends with 0x1A, the MS-DOS end-of-file mark */
} sjis_text_info;

void sjis_analyze(const uint8_t *data, size_t size, sjis_text_info *info);
/* True when the bytes read as Shift-JIS text (a few stray bytes are tolerated). */
bool sjis_looks_like_text(const uint8_t *data, size_t size, sjis_text_info *info);

/*
 * Converts to a malloc'ed UTF-8 buffer (not NUL-terminated). Bytes that are
 * not valid Shift-JIS, and characters the host tables do not map, become
 * U+FFFD; replaced (optional) receives their number. A final 0x1A is dropped
 * when drop_eof.
 */
bool sjis_to_utf8(const uint8_t *data, size_t size, bool drop_eof, uint8_t **out, size_t *out_size,
                  size_t *replaced);

/* UTF-8 form of a raw name or '/'-separated path, for display. A lost first byte shows as '?'. */
void sjis_display_name(const char *raw, bool deleted, char *out, size_t capacity);

/*
 * Name usable as a host file name: UTF-8, characters that Windows rejects
 * replaced with '_', reserved device names prefixed with '_'. A lost first
 * byte (deleted entry) becomes '_'.
 */
void sjis_host_name(const char *raw, bool deleted, char *out, size_t capacity);

#endif
