/*
 * The game's flow, rewritten in the files below: what runs between the acts
 * and around them, from the boot program to the music mode.
 *
 *  - game_flow.c: VAL1's start (the command line, the developer menu asked
 *    for, the disks of the start, the sound effects loaded), the sequence of
 *    the scenes (a scene replayed after Yuko's death, the cutscene or visual
 *    scene after an act, its disks), the save (the boot sector of disk B:
 *    the state of the game, read back at a new start), the messages of the
 *    windows between the acts, a check of the program's own data;
 *  - developer_menu.c: the developer menu (SHIFT+W at the start: the scene
 *    to start from, GAME-SKIP, VISUAL-SKIP, MUTEKI) and the developer
 *    equipment (SHIFT+W at a new game);
 *  - overlays.c: the overlays (the visual scenes ACT3-5, the music mode
 *    MMODE, the ending ENDING) read from the disk by a reader of VAL1's own
 *    (directory and FAT in text VRAM, the disk asked for when a read
 *    fails), run at $8000; each overlay carries a copy of that reader, and
 *    ACT3-5 and MMODE begin the same way (vectors, video, palettes, mode);
 *    MMODE's other routines are copies of the visual scenes' (visual.h);
 *  - cutscene.c: VAL1's script runner (the script of a cutscene read, its
 *    commands run up to its end or a key) and the routines of the cutscene
 *    engine left over from 10.2-10.3, in both copies (GLANG, VAL1): the
 *    special effects (TOKUSHU: a picture zoomed, pages scrolled, rectangles
 *    filled in a dissolve), the screen modes, BGMASK, the page clears, the
 *    window scrolled up a line, the wait for a key when a window is full;
 *  - boot.c: VBOOT, the boot program: its exception handlers and its
 *    switches to supervisor mode;
 *  - opening.c: the opening's own routines (GLANG): its script and its
 *    settings read, its controls;
 *  - music_mode.c: the music mode's main program (MMODE).
 *
 * Where a routine calls one not rewritten yet, the C calls the translated
 * code (v2r_call); the comparisons check what that code does as well.
 */
#ifndef V2_VALIS2_GAME_H
#define V2_VALIS2_GAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "native/rewrite.h"

/* VAL1's variables of the game's flow. */
enum {
    V_GAME_SKIP = 0x097B18,    /* word: set: the acts are skipped (the developer menu) */
    V_VISUAL_SKIP = 0x097B1A,  /* word: set: the cutscenes are skipped */
    V_COMMAND_LINE = 0x09813A, /* word: the first character of the command line (0: none) */
    V_DEVELOPER = 0x0FFFE0,    /* word: set by the opening: start in the music mode */
    V_SCENE_AFTER = 0x097BF2,  /* word: what follows the act (0 none, 1-2 a script, 3+ overlay) */
    V_SAVE_MENU = 0x097B5C,    /* word: set: "continue" chosen at the start */
    V_SAVE_SKIPPED = 0x097B8C, /* word: set: "do not save" chosen after an act */
    GAME_STATE = 0x0975CA,     /* the state saved: $11F bytes from here */
    GAME_STATE_END = 0x0976E8,
    GAME_STATE_KEPT = 0x0976EE, /* the state at the start of a scene, back after a death */
    READ_AREA = 0x0D5A6E        /* a buffer of VAL1 ($1E000 bytes) */
};

/* Registers kept and put back (MOVEM). */
typedef struct game_registers {
    uint32_t d[8], a[7];
} game_registers;

static inline game_registers game_keep(const v2r_ctx *r)
{
    game_registers k;

    for (unsigned n = 0; n < 8; ++n) {
        k.d[n] = v2r_d(r, n);
    }
    for (unsigned n = 0; n < 7; ++n) {
        k.a[n] = v2r_a(r, n);
    }
    return k;
}

/* The registers of the masks put back (bit n: Dn, An). */
static inline void game_restore(v2r_ctx *r, const game_registers *k, unsigned d, unsigned a)
{
    for (unsigned n = 0; n < 8; ++n) {
        if ((d >> n) & 1u) {
            v2r_set_d(r, n, k->d[n]);
        }
    }
    for (unsigned n = 0; n < 7; ++n) {
        if ((a >> n) & 1u) {
            v2r_set_a(r, n, k->a[n]);
        }
    }
}

enum { GAME_ALL_D = 0xFFu, GAME_ALL_A = 0x7Fu };

/* An address plus a word sign-extended (an index register .w). */
static inline uint32_t game_indexed(uint32_t address, uint32_t index)
{
    return address + (uint32_t)(int32_t)(int16_t)(uint16_t)index;
}

/* game_flow.c */
void game_supervisor_layers_off(v2r_ctx *r);
void game_supervisor_layers_on(v2r_ctx *r);

/* file_loading.c (act.h): the file read packed unpacked (VAL1). */
void unpack_picture(v2r_ctx *r);

/* overlays.c */
void overlay_load(v2r_ctx *r);
void overlay_nmi(v2r_ctx *r); /* exception handlers (VBOOT has the same) */
void overlay_return(v2r_ctx *r);
void overlay_error(v2r_ctx *r);

/* cutscene.c */
void cutscene_run_val1(v2r_ctx *r);
void cutscene_mode_256(v2r_ctx *r);

/* developer_menu.c */
void developer_menu(v2r_ctx *r);
void developer_equipment_asked(v2r_ctx *r);
void developer_shift_w(v2r_ctx *r);

/* The tables of each file. */
extern const v2r_routine v2_game_flow_table[];
extern const size_t v2_game_flow_table_count;
extern const v2r_routine v2_developer_menu_table[];
extern const size_t v2_developer_menu_table_count;
extern const v2r_routine v2_overlays_table[];
extern const size_t v2_overlays_table_count;
extern const v2r_routine v2_boot_table[];
extern const size_t v2_boot_table_count;
extern const v2r_routine v2_opening_table[];
extern const size_t v2_opening_table_count;
extern const v2r_routine v2_music_mode_table[];
extern const size_t v2_music_mode_table_count;

/*
 * music_mode.c: up and down in the music mode, read once a frame. The game
 * goes to another song at every read while a direction is held (a song every
 * three frames on the machine, eighteen a second): too fast to stop on one.
 * Here a press goes to the next song at once; held, the songs then follow
 * after a pause, at a pace one can stop at, as a keyboard repeats a key.
 */
enum {
    V2_MUSIC_MODE_REPEAT_DELAY =
        24,                        /* reads (frames) a direction is held before the songs follow */
    V2_MUSIC_MODE_REPEAT_EVERY = 8 /* then a song every so many reads */
};
typedef struct v2_music_mode_held {
    uint32_t way;   /* the directions held at the last read */
    unsigned reads; /* reads since they were pressed */
} v2_music_mode_held;
/* The directions to act on at this read (way: those held now), 0 for none. */
uint32_t v2_music_mode_way(v2_music_mode_held *held, uint32_t way);

/* Where they can be taken up again from a state of the game (native/rewrite.h). */
extern const v2r_resume v2_game_flow_resumes[];
extern const size_t v2_game_flow_resumes_count;
extern const v2r_resume v2_boot_resumes[];
extern const size_t v2_boot_resumes_count;
size_t v2_valis2_cutscene_routines(v2r_routine *out);

#endif
