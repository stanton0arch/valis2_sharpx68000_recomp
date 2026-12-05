/*
 * The opening passed over a part at a time.
 *
 * The opening is a single script of GLANG (cutscene.c) in three parts: the
 * logo (RENO), the story, the title screen. In the game, the magic key
 * (RETURN or trigger B: A, Start or Enter on the host), read between two
 * lines of the script, ends the script at once: the three parts go together.
 * Parted (the program's choice, valis2's default), a press passes the part
 * under way only:
 *  - in the logo: its sample stopped, the text shown again, page 0 put back
 *    where the logo's rise leaves it and the logo's text cleared, then on to
 *    the logo's fade, which leads to the story from its start;
 *  - in the logo's fade (up to the story's screen mode): counted, nothing
 *    more (the story comes next anyway);
 *  - in the story: the sample stopped, the screen faded out as at the end of
 *    the opening (sound, palettes, text; the other presses made up to then
 *    count for nothing), then, unseen and in no time, what the title screen
 *    takes from the story made again (the story's palettes registered, its
 *    last bank of effects, the four pictures of the title), and the title
 *    screen from its start;
 *  - in the title screen: the opening ends, as in the game.
 * A press is one going down of the key as the machine is given it (the
 * program notes each one, v2_opening_note_keys): held, the key passes one
 * part only; let go before the script reads the keys again, it is not
 * missed (the game reads them only between two lines, some of which last
 * more than a second). A press noted cuts short the script's waits (WAIT,
 * and MOJI's between its characters) up to the next reading of the keys;
 * without one, they last as long as in the game, the machine's time
 * unchanged. The press the system software makes for the opening not to be
 * played (at the first reading of the keys: valis2's "Opening: No") passes
 * the whole of it, as F5 does (the music mode). Each pass goes on with the
 * script as it is: the lines skipped that set variables are run (in no
 * time), the subroutines' returns forgotten.
 *
 * The parts are found in the compiled script (the opening's own, in any
 * language): its end, the first END line; the logo, from the first MODE line;
 * the logo's fade, its first GHENCLS line; the story, from the second MODE
 * line; the title screen, from the line after the last ENDWHILE line before
 * the first "MSTART(43," line (the title's song). The lines the title screen
 * takes from the story are looked for in it; without them, a press in the
 * story ends the opening, as in the game. A script without the parts (that
 * of the title's music, lang/scripts.h) runs as in the game. Only while the
 * rewritten routines run: compared, the game as it is.
 */
#ifndef V2_VALIS2_OPENING_PARTS_H
#define V2_VALIS2_OPENING_PARTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "native/rewrite.h"

/* The program's choice (false by default: the whole opening at a press, as in the game). */
void v2_opening_set_parted(bool parted);
bool v2_opening_parted(void);

/*
 * The opening's magic key as the machine is given it, at each change of the
 * keys or of the first joystick (live or replayed alike): RETURN held, the
 * joystick's byte (trigger B). Each going down is noted as a press.
 */
void v2_opening_note_keys(bool return_held, uint8_t joystick_1);

/* ---------------------------------------------------------------------------------------------
 * For the cutscene engine (cutscene.c)
 */

typedef enum opening_part {
    OPENING_LOGO,      /* from the first line to the logo's fade */
    OPENING_LOGO_FADE, /* the logo's fade, up to the story's screen mode */
    OPENING_STORY,
    OPENING_TITLE /* the title screen, up to the end */
} opening_part;

/* Offsets of lines in the compiled script (the first byte of the line). */
typedef struct opening_marks {
    uint32_t logo_fade;
    uint32_t story;
    uint32_t title;
    uint32_t end;    /* the END line: what follows are subroutines and blocks */
    bool title_made; /* the lines the title screen takes from the story found in it */
} opening_marks;

/*
 * The compiled script's line after the one at offset (its CR LF passed), or
 * size when there is none.
 */
uint32_t opening_next_line(const uint8_t *compiled, uint32_t size, uint32_t line);
/* The parts of the compiled script (size bytes); false when it does not have them. */
bool opening_find_marks(const uint8_t *compiled, uint32_t size, opening_marks *m);
/* The part a line of the script before its end belongs to. */
opening_part opening_part_of(const opening_marks *m, uint32_t line);

/*
 * The lines run before going on with the logo's fade, compiled, into out
 * (at most capacity bytes); their size, 0 when they do not fit.
 */
uint32_t opening_logo_lines(uint8_t *out, uint32_t capacity);
/*
 * The lines run before going on with the title screen, compiled, into out:
 * the story's own (its GPAREG lines, its last MKLOAD, those that make the
 * title's pictures); their size, 0 when the story lacks one or they do not fit.
 */
uint32_t opening_title_lines(const uint8_t *compiled, uint32_t size, const opening_marks *m,
                             uint8_t *out, uint32_t capacity);

/* The presses noted so far (a count that only goes up). */
uint32_t opening_presses(void);

/*
 * A wait of GLANG's script (WAIT, script_commands.c; MOJI's, text.c): the
 * delay of so many cycles, cut short by a press noted and not yet taken
 * while a parted opening runs (cutscene.c).
 */
void opening_wait(v2r_ctx *r, uint64_t cycles);

#endif
