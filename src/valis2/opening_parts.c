/*
 * The opening passed over a part at a time: the program's choice, the parts
 * of the compiled script, the lines run before going on (opening_parts.h).
 *
 * A compiled line is $FE, the command's number and the rest of the line
 * after the keyword (its arguments in brackets, then whatever follows them),
 * or $FF and an assignment; each ends at a CR followed by an LF (script.c).
 */
#include "valis2/opening_parts.h"

#include <string.h>

enum { CR = 0x0D, LF = 0x0A, LINE = 0xFE };

#define NONE UINT32_MAX /* no line */

/* The commands' numbers (the keyword table of the script engine). */
enum {
    COMMAND_END = 2,
    COMMAND_GLOAD = 3,
    COMMAND_ENDWHILE = 6,
    COMMAND_TFILL = 14,
    COMMAND_MODE = 18,
    COMMAND_GHENCLS = 20,
    COMMAND_HOME = 23,
    COMMAND_MSTART = 24,
    COMMAND_GFILL = 29,
    COMMAND_TOKUSHU = 34,
    COMMAND_GPAREG = 45,
    COMMAND_MKLOAD = 52
};

/* The title's song (MSTART's first argument). */
static const char k_title_song[] = "(43,";

typedef struct line_text {
    uint8_t command;
    const char *arguments;
} line_text;

/* Before the logo's fade: the text shown (the logo hides it as it turns), page 0 back where the
   logo's rise leaves it, the logo's text cleared. */
static const line_text k_logo_lines[] = {
    {COMMAND_TOKUSHU, "(6)"},
    {COMMAND_HOME, "(0)"},
    {COMMAND_TFILL, "(0,0,511,255,0)"},
};

/*
 * The title screen's pictures as the story makes them: kept from the disk
 * (the fourth, OP092, the title draws itself), then drawn below the part of
 * the pages shown, where the title finds its words and its "II".
 */
static const line_text k_title_pictures[] = {
    {COMMAND_GLOAD, "(0,256,0,OP091,4,34)"}, {COMMAND_GLOAD, "(0,384,0,OP094,4,35)"},
    {COMMAND_GLOAD, "(0,256,1,OP093,4,36)"}, {COMMAND_GLOAD, "(0,128,1,OP092,4,37)"},
    {COMMAND_GFILL, "(0,256,511,511,1,0)"},  {COMMAND_GLOAD, "(0,256,1,OP093,5,36)"},
    {COMMAND_GFILL, "(0,384,511,511,0,0)"},  {COMMAND_GLOAD, "(0,384,0,OP094,5,35)"},
    {COMMAND_GFILL, "(0,256,511,383,0,0)"},  {COMMAND_GLOAD, "(0,256,0,OP091,5,34)"},
};

enum { JOYSTICK_TRIGGER_B = 0x40 }; /* a bit at 0 when held */

static bool g_parted;
static bool g_magic_held;
static uint32_t g_presses;

void v2_opening_set_parted(bool parted)
{
    g_parted = parted;
}

bool v2_opening_parted(void)
{
    return g_parted;
}

void v2_opening_note_keys(bool return_held, uint8_t joystick_1)
{
    const bool magic = return_held || (joystick_1 & JOYSTICK_TRIGGER_B) == 0;

    if (magic && !g_magic_held) {
        ++g_presses;
    }
    g_magic_held = magic;
}

uint32_t opening_presses(void)
{
    return g_presses;
}

uint32_t opening_next_line(const uint8_t *compiled, uint32_t size, uint32_t line)
{
    uint32_t at = line;

    for (;;) {
        while (at < size && compiled[at] != CR) {
            ++at;
        }
        if (at + 1u >= size) {
            return size;
        }
        ++at;
        if (compiled[at] == LF) {
            return at + 1u;
        }
    }
}

/* The command of a line, 0 for an assignment. */
static uint8_t command_of(const uint8_t *compiled, uint32_t size, uint32_t line)
{
    return line + 1u < size && compiled[line] == LINE ? compiled[line + 1u] : 0;
}

/* Whether the rest of a command line starts with text. */
static bool rest_starts(const uint8_t *compiled, uint32_t size, uint32_t line, const char *text)
{
    const size_t length = strlen(text);

    return line + 2u + length <= size && memcmp(compiled + line + 2u, text, length) == 0;
}

/* The first line of [from, to) with that command whose rest starts with arguments; NONE if none. */
static uint32_t find_line(const uint8_t *compiled, uint32_t size, uint32_t from, uint32_t to,
                          const line_text *wanted)
{
    for (uint32_t line = from; line < to; line = opening_next_line(compiled, size, line)) {
        if (command_of(compiled, size, line) == wanted->command &&
            rest_starts(compiled, size, line, wanted->arguments)) {
            return line;
        }
    }
    return NONE;
}

bool opening_find_marks(const uint8_t *compiled, uint32_t size, opening_marks *m)
{
    uint32_t logo = NONE;
    uint32_t fade = NONE;
    uint32_t story = NONE;
    uint32_t song = NONE;
    uint32_t last_endwhile = NONE;
    uint32_t end = NONE;

    memset(m, 0, sizeof *m);
    for (uint32_t line = 0; line < size; line = opening_next_line(compiled, size, line)) {
        const uint8_t command = command_of(compiled, size, line);

        if (command == COMMAND_END) {
            end = line;
            break;
        }
        if (command == COMMAND_MODE && story == NONE) {
            if (logo == NONE) {
                logo = line;
            } else {
                story = line;
            }
        } else if (command == COMMAND_GHENCLS && logo != NONE && story == NONE && fade == NONE) {
            fade = line;
        } else if (story != NONE && song == NONE) {
            if (command == COMMAND_ENDWHILE) {
                last_endwhile = line;
            } else if (command == COMMAND_MSTART &&
                       rest_starts(compiled, size, line, k_title_song)) {
                song = line;
            }
        }
    }
    if (end == NONE || fade == NONE || story == NONE || song == NONE || last_endwhile == NONE) {
        return false;
    }
    m->logo_fade = fade;
    m->story = story;
    m->title = opening_next_line(compiled, size, last_endwhile);
    m->end = end;
    m->title_made = opening_title_lines(compiled, size, m, NULL, NONE) != 0;
    return true;
}

opening_part opening_part_of(const opening_marks *m, uint32_t line)
{
    if (line < m->logo_fade) {
        return OPENING_LOGO;
    }
    if (line < m->story) {
        return OPENING_LOGO_FADE;
    }
    return line < m->title ? OPENING_STORY : OPENING_TITLE;
}

/* Bytes appended to out (counted only when out is NULL); false when they do not fit. */
static bool put(uint8_t *out, uint32_t capacity, uint32_t *written, const void *bytes,
                uint32_t count)
{
    if (count > capacity || *written > capacity - count) {
        return false;
    }
    if (out != NULL) {
        memcpy(out + *written, bytes, count);
    }
    *written += count;
    return true;
}

/* A line compiled from its command and arguments. */
static bool put_line(uint8_t *out, uint32_t capacity, uint32_t *written, const line_text *line)
{
    const uint8_t head[2] = {LINE, line->command};
    static const uint8_t tail[2] = {CR, LF};

    return put(out, capacity, written, head, sizeof head) &&
           put(out, capacity, written, line->arguments, (uint32_t)strlen(line->arguments)) &&
           put(out, capacity, written, tail, sizeof tail);
}

/* A line of the script copied, its CR LF included. */
static bool put_copy(const uint8_t *compiled, uint32_t size, uint32_t line, uint8_t *out,
                     uint32_t capacity, uint32_t *written)
{
    const uint32_t next = opening_next_line(compiled, size, line);

    return put(out, capacity, written, compiled + line, next - line);
}

uint32_t opening_logo_lines(uint8_t *out, uint32_t capacity)
{
    uint32_t written = 0;

    for (size_t i = 0; i < sizeof k_logo_lines / sizeof k_logo_lines[0]; ++i) {
        if (!put_line(out, capacity, &written, &k_logo_lines[i])) {
            return 0;
        }
    }
    return written;
}

uint32_t opening_title_lines(const uint8_t *compiled, uint32_t size, const opening_marks *m,
                             uint8_t *out, uint32_t capacity)
{
    uint32_t written = 0;
    uint32_t effects = NONE;

    /* The story's palettes registered (the title shows ten of them), in its order. */
    for (uint32_t line = m->story; line < m->title;
         line = opening_next_line(compiled, size, line)) {
        const uint8_t command = command_of(compiled, size, line);

        if (command == COMMAND_GPAREG) {
            if (!put_copy(compiled, size, line, out, capacity, &written)) {
                return 0;
            }
        } else if (command == COMMAND_MKLOAD) {
            effects = line;
        }
    }
    /* Its last bank of effects (the title plays one of them). */
    if (effects == NONE || !put_copy(compiled, size, effects, out, capacity, &written)) {
        return 0;
    }
    for (size_t i = 0; i < sizeof k_title_pictures / sizeof k_title_pictures[0]; ++i) {
        const uint32_t line = find_line(compiled, size, m->story, m->title, &k_title_pictures[i]);

        if (line == NONE || !put_copy(compiled, size, line, out, capacity, &written)) {
            return 0;
        }
    }
    return written;
}
