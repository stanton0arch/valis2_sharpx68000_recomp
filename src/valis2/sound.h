/*
 * The sound drivers, shared by the files that rewrite them.
 *
 * The game's driver is SND_XDRV ("X68k Proffisional Sound Driver for
 * VALIS2"), started by VBOOT before VAL1 and left resident; ENDING carries a
 * copy of its core. It plays music on the YM2151 (FM channels 0 to 6, and an
 * ADPCM rhythm track), FM sound effects on channel 7 and ADPCM samples on
 * the MSM6258, through DMA channel 3. The program reaches it by TRAP #0:
 *   D0.w < 0      one of 32 functions (D0.w & 31; -1 is 31): tables given,
 *                 volume, fade, counters read...
 *   D0.w $00-$FF  a song of the song data ($FF: the music stopped)
 *   $1xx, $3xx    an ADPCM sample (two tables), D1.w its priority (low byte)
 *                 and pan (high byte, 0 for the sample's own)
 *   $2xx          an FM sound effect, D1.w its priority (and its pan)
 * The core runs on two interrupts: the OPM's timer B (a tick of the music)
 * and the MFP's timer D (fades, the steps of an FM effect, and a watch on the
 * OPM's timer). SND_XDRV puts an outer handler on TRAP #0 in front of the
 * core (moved to TRAP #1): it plays a music by number, unpacked from an
 * archive, with the loop flag and volume of a table of titles, and passes
 * the other commands on.
 *
 * The opening (GLANG) has a driver of its own, of another design (see
 * sound_glang.c), and both VAL1 and GLANG wrap their calls to the drivers in
 * small routines that the script engine's commands use (sound_calls.c).
 */
#ifndef V2_VALIS2_SOUND_H
#define V2_VALIS2_SOUND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "native/rewrite.h"
#include "valis2/routines.h"

/* The sound chips and their DMA channel. */
enum {
    OPM_ADDRESS = 0xE90001, /* YM2151: register number */
    OPM_DATA = 0xE90003,    /* YM2151: register value (read: status) */
    ADPCM_COMMAND = 0xE92001,
    PPI_PORT_C = 0xE9A005,  /* bits 0-1: ADPCM pan (set: muted), bits 2-3: sample rate */
    PPI_CONTROL = 0xE9A007, /* port C bits set and cleared one at a time */
    DMAC3_CSR = 0xE840C0,   /* DMA channel 3 (ADPCM) */
    DMAC3_CER = 0xE840C1,
    DMAC3_OCR = 0xE840C5,
    DMAC3_CCR = 0xE840C7,
    DMAC3_MTC = 0xE840CA,
    DMAC3_DAR = 0xE840D4,
    DMAC3_BTC = 0xE840DA,
    DMAC3_BAR = 0xE840DC
};

/* The entries of the game driver's routines in one copy (0: not in that copy). */
typedef struct sound_driver_code {
    /* The core. */
    uint32_t install;    /* takes the interrupts and TRAP #0 */
    uint32_t command;    /* TRAP #0 (SND_XDRV: TRAP #1) handler */
    uint32_t nothing[3]; /* functions that do nothing */
    uint32_t get_ticks, set_volume, ct2_off, ct2_on, set_chain_end, set_fade, release,
        set_stop_at_end, set_voices, set_adpcm_effects, set_fm_effects, set_samples, set_songs,
        get_adpcm_state, get_pattern;
    uint32_t silence;       /* key off, timers stopped, operators muted */
    uint32_t tick;          /* OPM timer B handler */
    uint32_t fm_tick;       /* a tick of an FM track */
    uint32_t rhythm_tick;   /* a tick of the rhythm track */
    uint32_t effect_tick;   /* a tick of the effect track */
    uint32_t effect_number; /* an FM effect started by the effect track */
    uint32_t fm_effect_reset;
    uint32_t fm_effect_start;
    uint32_t timer_d; /* MFP timer D handler */
    uint32_t adpcm_reset;
    uint32_t adpcm_play;
    uint32_t adpcm_end;   /* DMA end handler */
    uint32_t adpcm_error; /* DMA error handler */

    /* Around it. */
    uint32_t outer;        /* SND_XDRV: the outer TRAP #0 handler */
    uint32_t music_start;  /* ENDING: a music started by number */
    uint32_t pattern_read; /* ENDING: TRAP #0 -1 */
    uint32_t entry_table;  /* pointers to the entries of a loaded file */
} sound_driver_code;

/* Where one copy of the game driver keeps its things (listing addresses). */
typedef struct sound_driver {
    sound_driver_code code;
    uint32_t code_vars; /* the variables kept in the driver's code (SND_XDRV $900292) */
    uint32_t tables;    /* the DMA chain and the tables (SND_XDRV $9024A8) */
    uint32_t vars;      /* the variables (SND_XDRV $934564) */

    /* The music by number. */
    uint32_t titles;      /* 64 bytes per music: loop flag word, volume word, title */
    uint32_t archive;     /* the packed songs, each after its size (long) and 4 bytes */
    uint32_t song_buffer; /* where the music played is unpacked */
    uint32_t mute;        /* SND_XDRV: word, set: the music is not played (command $7Fxx) */
    const lzss_copy *lzss;
    uint32_t file_size; /* long: the size of the file read last */
} sound_driver;

/* sound_drivers.c: the copies. */
extern const sound_driver v2_sound_snd_xdrv;
extern const sound_driver v2_sound_ending;

/* sound_driver.c: the routines, made at run time for both copies; out NULL counts them. */
size_t v2_sound_driver_routines(v2r_routine *out, const char *module, const sound_driver *s);

/* sound_glang.c: the opening's driver and its script engine's routines. */
extern const v2r_routine v2_sound_glang[];
extern const size_t v2_sound_glang_count;
extern const v2r_routine v2_sound_glang_probes[]; /* not attachable: probes only */
extern const size_t v2_sound_glang_probes_count;
void sound_glang_music_start(v2r_ctx *r, uint32_t stack);  /* MSTART */
void sound_glang_music_stop(v2r_ctx *r, uint32_t stack);   /* MOFF */
void sound_glang_music_wait(v2r_ctx *r, uint32_t stack);   /* MMACHI */
void sound_glang_effect(v2r_ctx *r, uint32_t stack);       /* MKOUKA */
void sound_glang_effects_load(v2r_ctx *r, uint32_t stack); /* MKLOAD */
void sound_glang_nothing(v2r_ctx *r, uint32_t stack);      /* MFOUT, FMKOUKA */

/* sound_calls.c: VAL1's calls to the game's driver. */
extern const v2r_routine v2_sound_val1[];
extern const size_t v2_sound_val1_count;

/* sound_calls.c: what the commands of the script engines hand over to (script.h). */
struct script_sound;
extern const struct script_sound v2_sound_calls_glang;
extern const struct script_sound v2_sound_calls_val1;

#endif
