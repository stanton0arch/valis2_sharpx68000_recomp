/*
 * VAL1's calls to the game's sound driver: the routines its script engine's
 * commands and its own code go through. Each reaches the driver by TRAP #0
 * (sound.h), unless the sound is off; a music already playing is not
 * started again. The tables of the sound routines the script engines' commands use.
 */
#include "valis2/script.h"
#include "valis2/sound.h"

enum {
    V_SOUND_OFF = 0x090E0C,     /* word: set: no sound */
    V_MUSIC_PLAYING = 0x09BC28, /* word: the music playing (0: none) */
    V_FM_EFFECT = 0x09BC2A,     /* word: the FM effect asked for */
    V_FM_REQUEST = 0x09BC2C,    /* word: its priority and pan */
    V_ADPCM_EFFECT = 0x09BC2E,  /* word: the ADPCM effect asked for */
    V_MUSIC_NUMBER = 0x09BC30,  /* word: the music asked for */
    V_PATTERN = 0x09BC32,       /* word: the pattern the music is at */
    V_EFFECT_PRIORITY = 0x09BC38,
    V_MUSIC_KEPT = 0x08C13C, /* word: the music last started */
    V_MUSIC_WAIT = 0x08C182, /* word: the pattern MMACHI waits for */
    V_NOTHING_A = 0x08C1C0,  /* routines that do nothing */
    V_NOTHING_B = 0x08C1C2,
    V_NOTHING_C = 0x08C196
};

#define FUNCTION_FADE UINT32_C(0xFFFFFFF5) /* -11: a fade (D1: its speed) */

static bool sound_off(v2r_ctx *r)
{
    return v2r_rd16(r, V_SOUND_OFF) != 0;
}

static void nothing(v2r_ctx *r)
{
    (void)r;
}

/* The music asked for started (TRAP #0), the registers kept. */
static void music_command(v2r_ctx *r)
{
    const uint32_t d0 = v2r_d(r, 0);
    const uint32_t d1 = v2r_d(r, 1);

    v2r_wr16(r, V_MUSIC_KEPT, v2r_rd16(r, V_MUSIC_NUMBER));
    v2r_set_d(r, 0, v2r_rd16(r, V_MUSIC_NUMBER));
    v2r_set_d(r, 1, 0);
    v2r_trap(r, 0);
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 1, d1);
}

/* MSTART: the music asked for, unless it plays already. */
static void music_start(v2r_ctx *r)
{
    uint16_t playing;

    if (sound_off(r)) {
        return;
    }
    playing = v2r_rd16(r, V_MUSIC_PLAYING);
    v2r_set_d16(r, 0, playing);
    if (playing != 0 && playing == v2r_rd16(r, V_MUSIC_NUMBER)) {
        return;
    }
    music_command(r);
    v2r_wr16(r, V_MUSIC_PLAYING, v2r_rd16(r, V_MUSIC_NUMBER));
}

/* MFOUT: the music faded out, 4 timer D interrupts a step. */
static void fade_out(v2r_ctx *r)
{
    if (sound_off(r)) {
        return;
    }
    v2r_set_d(r, 0, FUNCTION_FADE);
    v2r_set_d(r, 1, 4);
    v2r_trap(r, 0);
    v2r_wr16(r, V_MUSIC_PLAYING, 0);
}

/* FMKOUKA: the FM effect asked for. */
static void fm_effect(v2r_ctx *r)
{
    if (sound_off(r)) {
        return;
    }
    v2r_set_d16(r, 0, (uint16_t)(0x200u + v2r_rd16(r, V_FM_EFFECT)));
    v2r_set_d(r, 1, v2r_rd16(r, V_FM_REQUEST));
    v2r_trap(r, 0);
}

/* An ADPCM effect, priority 10 (whatever the sound). */
static void adpcm_effect(v2r_ctx *r)
{
    const uint16_t number = v2r_rd16(r, V_ADPCM_EFFECT);

    v2r_set_d16(r, 1, number);
    v2r_set_d16(r, 0, (uint16_t)(0x300u + number));
    v2r_set_d(r, 1, 10);
    v2r_trap(r, 0);
}

/* MKLOAD: a routine that does nothing. */
static void effects_load(v2r_ctx *r)
{
    if (sound_off(r)) {
        return;
    }
    v2r_set_a(r, 0, V_NOTHING_A);
}

/* MOFF: the music faded out at once (a step per interrupt), the registers kept. */
static void music_stop(v2r_ctx *r)
{
    const uint32_t d0 = v2r_d(r, 0);
    const uint32_t d1 = v2r_d(r, 1);

    if (sound_off(r)) {
        return;
    }
    v2r_set_d(r, 0, FUNCTION_FADE);
    v2r_set_d(r, 1, 1);
    v2r_trap(r, 0);
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 1, d1);
}

/* MMACHI: waits until the music has reached the pattern asked for. */
static void music_wait(v2r_ctx *r)
{
    if (sound_off(r)) {
        return;
    }
    for (;;) {
        const uint16_t wanted = v2r_rd16(r, V_MUSIC_WAIT);

        v2r_set_d16(r, 0, wanted);
        if ((int16_t)(uint16_t)(wanted - v2r_rd16(r, V_PATTERN)) < 0) {
            return;
        }
        v2r_wait_for_interrupt(r);
    }
}

/* MKOUKA: priority $64 noted, in supervisor mode; nothing played. */
static void effect(v2r_ctx *r)
{
    if (sound_off(r)) {
        return;
    }
    v2r_set_a(r, 0, v2_script_val1.code.enter_supervisor);
    script_enter_supervisor(r, &v2_script_val1);
    v2r_wr16(r, V_EFFECT_PRIORITY, 0x64);
    v2r_set_a(r, 0, V_NOTHING_B);
    v2r_set_a(r, 0, v2_script_val1.code.leave_supervisor);
    script_leave_supervisor(r, &v2_script_val1);
}

/* A routine that calls one that does nothing. */
static void call_nothing(v2r_ctx *r)
{
    if (sound_off(r)) {
        return;
    }
    v2r_set_a(r, 0, V_NOTHING_C);
}

#define V(entry, run) {"VAL1", entry, run, "sound_val1_" #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_sound_val1[] = {
    V(0x08C0A2, music_start),  V(0x08C0CA, fade_out),      V(0x08C0E2, fm_effect),
    V(0x08C100, adpcm_effect), V(0x08C112, effects_load),  V(0x08C124, music_stop),
    V(0x08C140, music_wait),   V(0x08C158, effect),        V(0x08C184, call_nothing),
    V(0x08C196, nothing),      V(0x08C198, music_command), V(0x08C1BC, nothing),
    V(0x08C1C0, nothing),      V(0x08C1C2, nothing),
};

const size_t v2_sound_val1_count = sizeof v2_sound_val1 / sizeof v2_sound_val1[0];

/* As the script engine's commands call them (the stack is of no use to these). */
#define AT_STACK(fn)                                                                               \
    static void fn##_call(v2r_ctx *r, uint32_t stack)                                              \
    {                                                                                              \
        (void)stack;                                                                               \
        fn(r);                                                                                     \
    }

AT_STACK(music_start)
AT_STACK(music_stop)
AT_STACK(music_wait)
AT_STACK(effect)
AT_STACK(effects_load)
AT_STACK(fade_out)
AT_STACK(fm_effect)

const script_sound v2_sound_calls_val1 = {music_start_call, music_stop_call,   music_wait_call,
                                          effect_call,      effects_load_call, fade_out_call,
                                          fm_effect_call};

const script_sound v2_sound_calls_glang = {
    sound_glang_music_start,  sound_glang_music_stop, sound_glang_music_wait, sound_glang_effect,
    sound_glang_effects_load, sound_glang_nothing,    sound_glang_nothing};