/*
 * What the game is doing, as far as its controls are concerned: the
 * rewritten routines note it as each part of the game starts and as it reads
 * the controls, and the program gives the game the host's keys and buttons as
 * that part wants them (frontend/controls.h).
 *
 * The note is kept by the program beside the machine: nothing of the machine
 * changes and no time passes. It is the last one made; the rewrites make it
 * whether they run or are compared, the translated code makes none (the phase
 * then stays V2_PHASE_NONE).
 */
#ifndef V2_VALIS2_PHASE_H
#define V2_VALIS2_PHASE_H

#include <stdint.h>

typedef enum v2_phase {
    V2_PHASE_NONE,     /* nothing noted yet, or between two parts (the end of an act) */
    V2_PHASE_OPENING,  /* the opening (GLANG's script): RETURN or trigger B skip it */
    V2_PHASE_CUTSCENE, /* a cutscene of the main program (its script): the magic key skips it */
    V2_PHASE_NEW_GAME, /* the window of a new game ("start", "continue"), Yuko's state then set */
    V2_PHASE_MENU,     /* another of the game's menus: the equipment screen, the save window,
                          the developer menu, the music mode */
    V2_PHASE_ACT,      /* Yuko's action */
    V2_PHASE_VISUAL,   /* a visual scene (ACT3 to ACT5): RETURN or trigger A leave it, SPACE or
                          trigger B go on at once */
    V2_PHASE_COUNT
} v2_phase;

/* The phase last noted. */
v2_phase v2_phase_now(void);

/* Notes a phase: the rewrites, and the program as a game starts (V2_PHASE_NONE). */
void v2_phase_note(v2_phase phase);

/* Its name, for the log. */
const char *v2_phase_name(v2_phase phase);

/*
 * The scene under way (1 to 21), read by the program in the main program's
 * memory (no access of the machine, no time): meaningful while the phase is
 * the action; 0 when it holds none.
 */
unsigned v2_phase_stage(const uint8_t *ram, uint32_t ram_size);

#endif
