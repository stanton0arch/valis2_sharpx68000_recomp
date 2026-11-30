/*
 * The texts of the ending (the overlay ENDING) that a language replaces, from
 * the language file ending.txt:
 *  - subtitles, as the English translation added them: strings of ASCII
 *    characters drawn half-width in sprites (lang/scripts.h, visual
 *    dialogue), shown in turn as the ending plays: a voice of the ending
 *    clears the window and shows the subtitle it starts with ("voices"), the
 *    next ones follow at given steps of the scenes ("timing": a key made of
 *    the step and the scene, and 1 for the next subtitle, 0 for the window
 *    cleared), at two moments of the long wait after voice $312
 *    ("countdown": the frames left) and at two steps of the fade before it
 *    ("steps"). In a subtitle, "{at X Y}" puts what follows at column X (1 to
 *    9, in half sprites... as the translation counts) and row Y; each quoted
 *    line of the entry is a line of the window. Taken from the language of
 *    the subtitles (--subtitles);
 *  - the cast ("credits"): lines of full-width characters (an ASCII character
 *    stands for its full-width form), four a page, each centred;
 *  - the ticker of the contest screen ("contest"): ASCII text drawn half-width
 *    in sprites as the translation draws it ('#' a pause, the last capital X
 *    where the game writes the clear number of the original text; each line
 *    break two spaces), or full-width text drawn as the original draws it
 *    ('Ｗ' a pause; the lines joined as they are).
 * What a language gives is put in main memory (V2_ENDING_AREA) when the game
 * starts; the ending's rewritten routines take it from there.
 */
#ifndef V2_LANG_ENDING_H
#define V2_LANG_ENDING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "disk/disk_set.h"
#include "lang/lang_file.h"

/* Where the texts of the ending go in main memory (in the scripts' area, after the scripts). */
enum { V2_ENDING_AREA = 0x144000, V2_ENDING_AREA_SIZE = 0x4000 };

/* The original texts of the ending in the overlay (listing addresses). */
enum {
    V2_ENDING_CAST = 0x0114F4,   /* lines of words ended by 0, then $FFFF */
    V2_ENDING_TICKER = 0x011E2A, /* words, up to $8197 */
    V2_ENDING_TICKER_END = 0x8197,
    V2_ENDING_TICKER_PAUSE = 0x8276
};

/* What is wrong with an entry of ending.txt (context: the caller's). */
typedef void (*v2_ending_report)(void *context, const char *id, unsigned line, const char *what);

/* A language's texts of the ending in the program's form. */
typedef struct v2_ending_data {
    uint8_t *subtitles; /* the strings, each ended by 0 */
    size_t subtitles_size;
    size_t subtitle_count;
    size_t *subtitle_at; /* offset of each */
    uint16_t *voices;    /* pairs: voice ($300 + n), subtitle index */
    size_t voice_count;  /* pairs */
    uint16_t *timing;    /* pairs: key, action */
    size_t timing_count; /* pairs */
    uint16_t countdown[2];
    uint16_t steps[2];
    bool have_timings; /* countdown and steps given */
    uint8_t *credits;  /* words: lines ended by 0, then $FFFF */
    size_t credits_size;
    uint8_t *contest; /* half-width: bytes ended by 0; full-width: words up to $8197 */
    size_t contest_size;
    bool contest_half_width;
} v2_ending_data;

/* The texts of an ending file (problems reported); false only when out of memory. */
bool v2_ending_encode(const v2_lang_file *file, v2_ending_data *out, v2_ending_report report,
                      void *context);
void v2_ending_data_free(v2_ending_data *d);

/* The lines of a subtitle for its bytes (tools): malloc'ed UTF-8 lines; false when not exact. */
bool v2_ending_subtitle_lines(const uint8_t *bytes, size_t size, char ***lines, size_t *count);
/* The lines of the cast for its words up to $FFFF (lines ended by 0 or CR LF). */
bool v2_ending_credits_lines(const uint8_t *words, size_t size, char ***lines, size_t *count);
/* The lines of a ticker: half-width bytes ended by 0 (CR LF between lines), or words up to $8197.
 */
bool v2_ending_contest_lines(const uint8_t *bytes, size_t size, bool half_width, char ***lines,
                             size_t *count);

/* What v2_ending_install() did. */
typedef struct v2_ending_report_out {
    unsigned subtitles; /* subtitles taken */
    bool credits, contest;
    size_t bytes;
} v2_ending_report_out;

/*
 * Puts the texts of the ending of the language directory dir (credits,
 * contest: NULL for none) and of the subtitles' (subtitles_dir) in memory,
 * those that differ from the original (read from the overlay on the disks).
 * False when memory is too short.
 */
bool v2_ending_install(const char *dir, const char *subtitles_dir, const v2_disk_set *set,
                       uint8_t *memory, size_t memory_size, v2_ending_report report, void *context,
                       v2_ending_report_out *done);

/* Back to the original ending (no subtitles). */
void v2_ending_reset(void);

/* Where the program finds them: 0 when the ending has none, or the original is in use. */
uint32_t v2_ending_subtitles(void); /* the strings */
uint32_t v2_ending_voices(void);    /* words: voice, offset of its subtitle; $FFFF $FFFF */
uint32_t v2_ending_timing(void);    /* words: key, action; $FFFF $FFFF */
uint16_t v2_ending_countdown(unsigned n);
uint16_t v2_ending_step(unsigned n);
uint32_t v2_ending_credits(void);
uint32_t v2_ending_contest(void);
bool v2_ending_contest_half_width(void);

#endif
