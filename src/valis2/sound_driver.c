/*
 * The game's sound driver: the core of SND_XDRV, the copy ENDING carries of
 * it, and what SND_XDRV and ENDING put around it (sound.h tells what the
 * driver does and how the program reaches it).
 *
 * A song (the song data holds several, one after the other):
 *   +$00  0, 'B', then its size (little-endian word: where the next one is)
 *   +$16  its tempo: timer B is set to 256 - $1312 / tempo
 *   +$17  a byte kept, not used
 *   +$1E  9 tracks of 4 bytes: 1 when present, its pan (bits 0-1, for the
 *         channel's output bits), the offset of its order list (from the
 *         song, little-endian)
 * Tracks 0 to 6 play FM channels 0 to 6, track 7 the rhythm (ADPCM samples)
 * and track 8 the effects (FM effects, on channel 7). An order list holds
 * the offsets of the patterns a track plays in turn, $FFFF at its end: the
 * track then starts again from the second pattern (the first one is an
 * introduction), or stops when songs must stop at their end (function -8).
 *
 * A pattern of an FM or rhythm track is made of events of 3 bytes: a note
 * (octave in bits 4-7, semitone in bits 0-3), its length in ticks and the
 * ticks it sounds (0: a rest). An event of length 0 is passed over, at once.
 * Some events are commands, with a length too: $E0 voice, $E1 volume, $E2
 * pan, $E4 detune (a byte more); $FD ends the pattern. The rhythm track
 * plays its sample (chosen by $E0) at each of its notes, whatever the note.
 * The events of the effect track are 2 bytes: an FM effect's number plus
 * one (0: none), then its length.
 *
 * An FM voice is 32 bytes: the channel's feedback and algorithm, a byte not
 * used, then the 4 operators' DT1/MUL, TL, KS/AR, D1R, DT2/D2R and D1L/RR,
 * in register order. The total levels of the carriers (which depend on the
 * algorithm) are the voice's or the volume command's, plus the fade and the
 * music volume, at most $7F; they are written again at each tick.
 *
 * An FM effect: its size (word), its voice, its pan (used when the command
 * gives none), then steps of 10 bytes: the step's length in timer D
 * interrupts (0 ends the effect), noise, the pitch (word), the LFO's wave,
 * frequency, phase and amplitude depths, the channel's sensitivities, and an
 * offset added to the total levels of the carriers.
 *
 * An ADPCM sample: its size (word), its rate (0-4: 7.8, 10.4, 3.9, 5.2 and
 * 7.8 kHz), its pan (when the command gives none), then the data. DMA
 * channel 3 sends it in array chain mode: the sample, then 32 bytes of
 * silence chained to themselves (or nothing, after function -12). A sample
 * of lower priority than the one playing is not played.
 *
 * The driver keeps a copy of the OPM registers it sets, and reads some of
 * them back from it. Before each write to the chip it waits for the chip:
 * the rewrite does not need that read.
 */
#include <string.h>

#include "valis2/delays.h"
#include "valis2/sound.h"

/* The variables kept in the driver's code (from code_vars). */
enum {
    TICKS = 0x00,         /* long: ticks of the music since it started */
    PATTERN = 0x04,       /* long: the pattern track 0 is at (from 1; 0: the song ended) */
    VOICES = 0x08,        /* long: the FM voices, 32 bytes each */
    ADPCM_EFFECTS = 0x0C, /* long: the samples of commands $3xx (a pointer each) */
    FM_EFFECTS = 0x10,    /* long: the FM effects of commands $2xx and of the effect track */
    SAMPLES = 0x14,       /* long: the samples of commands $1xx and of the rhythm track */
    SONGS = 0x18,         /* long: the song data */
    SAVED_VECTORS = 0x1C  /* 5 longs: DMA end, DMA error, timer D, OPM, TRAP #0 */
};

/* The DMA chain and the tables (from tables). */
enum {
    CHAIN = 0x00,     /* the sample: its data (long), its size (word), the next entry (long) */
    SILENCE = 0x0A,   /* 32 bytes of silence, the next entry itself */
    PANS = 0x14,      /* 4 bytes: the PPI's output bits of each pan */
    RATES = 0x18,     /* 5 pairs: the PPI's rate bits, the OPM's CT1 bit (8 MHz ADPCM clock) */
    KEY_CODES = 0x22, /* the OPM key code of each semitone */
    LEVELS = 0x8E     /* total levels of the volume command: 8 rows of 16 */
};

/* The variables (from vars). */
enum {
    STOP_AT_END = 0x000,        /* word: set: songs stop at the end of their order lists */
    SONG = 0x002,               /* long: the song played */
    SONG_BYTE = 0x006,          /* word: byte $17 of its header */
    ORDER_START = 0x008,        /* 8 longs: each track's order list */
    ORDER_AT = 0x028,           /* 8 longs: its next entry */
    DATA = 0x048,               /* 8 longs: where each track reads (0: the track is silent) */
    EFFECT_ORDER_AT = 0x068,    /* long: the effect track's (see above) */
    EFFECT_ORDER_START = 0x06C, /* long */
    EFFECT_DATA = 0x070,        /* long */
    FM_EFFECT_AT = 0x074,       /* long: the next step of the FM effect */
    FM_EFFECT_PRIORITY = 0x078, /* word */
    FM_EFFECT_ON = 0x07A,       /* word: $FFFF while an FM effect plays */
    RHYTHM_SAMPLE = 0x07C,      /* word: the rhythm track's sample */
    RHYTHM_REQUEST = 0x07E,     /* word: its priority (low byte) and pan (high byte) */
    TRACK_STATE = 0x080,        /* what a tick works on (from there, see below) */
    VOLUME = 0x0D2,             /* word: attenuation of the music, 0-$7F */
    FADE = 0x0D4,               /* word: attenuation of the fade, 0-$7F */
    FADE_SPEED = 0x0D6,         /* word: timer D interrupts per step of the fade (0: no fade) */
    FADE_COUNT = 0x0D8,         /* word */
    PLAYING = 0x0DA,            /* word: $FFFF while a song plays */
    TIMER_TICKS = 0x0DC,        /* word: ticks since timer D looked */
    WATCH = 0x0DE,              /* word: timer D interrupts before it looks again */
    LAST_COMMAND = 0x0E0,       /* word: D0 of the last command */
    LAST_ARGUMENT = 0x0E2,      /* word: its D1 */
    OPM_COPY = 0x0E4,           /* 256 bytes: what each OPM register was last set to */
    ADPCM_PRIORITY = 0x1E4,     /* word */
    CHAIN_END = 0x1E6,          /* word: negative: nothing chained after a sample */
    PPI_BITS = 0x1E8,           /* byte: rate and pan bits of the sample */
    ADPCM_STATE = 0x1E9         /* byte: $FF while a sample plays, else 0 or the DMA error */
};

/* What a tick works on, from TRACK_STATE (the tick's A2): bytes per track, words per track. */
enum {
    S_DURATION = 0x00,        /* 8 bytes: ticks left in each track's event */
    S_GATE = 0x08,            /* 8 bytes: ticks left before its key off ($FF: none) */
    S_LEVEL = 0x10,           /* 4 x 8 bytes: total level of each operator of each channel */
    S_EFFECT_DURATION = 0x30, /* byte: ticks left in the effect track's event */
    S_FM_EFFECT_STEP = 0x31,  /* byte: timer D interrupts left in the FM effect's step */
    S_KEY = 0x32,             /* 8 words: each channel's note, in 64ths of a semitone, plus 5 */
    S_DETUNE = 0x42           /* 8 words */
};

/* OPM registers. */
enum {
    OPM_TEST = 0x01, /* bit 1: LFO reset */
    OPM_KEY_ON = 0x08,
    OPM_NOISE = 0x0F,
    OPM_TIMER_A_HIGH = 0x10,
    OPM_TIMER_A_LOW = 0x11,
    OPM_TIMER_B = 0x12,
    OPM_TIMERS = 0x14,        /* timer control */
    OPM_LFO_FREQUENCY = 0x18, /* LFRQ */
    OPM_LFO_DEPTH = 0x19,     /* bit 7 set: phase depth, else amplitude depth */
    OPM_CONTROL = 0x1B,       /* CT1 (bit 7: ADPCM clock), CT2 (bit 6), LFO wave (bits 0-1) */
    OPM_CHANNEL = 0x20,       /* + channel: outputs (bits 6-7), feedback, algorithm (bits 0-2) */
    OPM_KEY_CODE = 0x28,
    OPM_KEY_FRACTION = 0x30,
    OPM_SENSITIVITY = 0x38, /* PMS, AMS */
    OPM_DETUNE_MULTIPLY = 0x40,
    OPM_TOTAL_LEVEL = 0x60,
    OPM_ATTACK = 0x80,  /* KS/AR, then D1R, DT2/D2R, D1L/RR */
    OPM_RELEASE = 0xE0, /* D1L/RR */
    OPM_OPERATOR = 8    /* from one operator's register to the next one's */
};

enum {
    MUSIC_CHANNELS = 7, /* FM channels 0-6; track 7 is the rhythm */
    TRACKS = 8,
    EFFECT_CHANNEL = 7,
    OPERATORS = 4,
    KEY_ON_ALL = 0x78,  /* the 4 operators */
    TIMERS_RUN = 0x3E,  /* timer B running, its interrupt on, both flags reset */
    MUTED_LEVEL = 0x7F, /* total level: silent */
    FAST_RELEASE = 0x0F,
    MAX_LEVEL = 0x7F,
    LAST_MUSIC = 0x21, /* the musics of the table of titles: 0 to $21 */
    TITLE_SIZE = 64
};

/* Pattern events. */
enum { EVENT_VOICE = 0xE0, EVENT_VOLUME = 0xE1, EVENT_PAN = 0xE2, EVENT_DETUNE = 0xE4 };
enum { END_OF_PATTERN = 0xFD, END_OF_ORDER = 0xFFFF, NO_GATE = 0xFF };

/* Exception vectors the driver takes. */
enum {
    VECTOR_TRAP0 = 0x080,
    VECTOR_TRAP11 = 0x0AC,
    VECTOR_OPM = 0x10C,
    VECTOR_TIMER_D = 0x110,
    VECTOR_DMA_END = 0x1A8,
    VECTOR_DMA_ERROR = 0x1AC
};

enum { IOCS_OPMINTST = 0x6A, IOCS_TIMERDST = 0x6B, TIMER_D_SETTING = 0x07FF };
enum { SR_MASK_ALL = 0x0700, ADPCM_DATA = 0xE92003 };

/* ---------------------------------------------------------------------------------------------
 * Helpers
 */

static uint8_t rd8(v2r_ctx *r, uint32_t at)
{
    return v2r_rd8(r, at);
}

static uint16_t rd16(v2r_ctx *r, uint32_t at)
{
    return v2r_rd16(r, at);
}

static uint32_t rd32(v2r_ctx *r, uint32_t at)
{
    return v2r_rd32(r, at);
}

static void wr8(v2r_ctx *r, uint32_t at, uint8_t value)
{
    v2r_wr8(r, at, value);
}

static void wr16(v2r_ctx *r, uint32_t at, uint16_t value)
{
    v2r_wr16(r, at, value);
}

static void wr32(v2r_ctx *r, uint32_t at, uint32_t value)
{
    v2r_wr32(r, at, value);
}

/* A byte less one (SUBQ.B #1), the result returned. */
static uint8_t decrement8(v2r_ctx *r, uint32_t at)
{
    const uint8_t value = (uint8_t)(rd8(r, at) - 1u);

    wr8(r, at, value);
    return value;
}

static uint16_t decrement16(v2r_ctx *r, uint32_t at)
{
    const uint16_t value = (uint16_t)(rd16(r, at) - 1u);

    wr16(r, at, value);
    return value;
}

/* A little-endian word of the song data, read byte by byte (it may be at any address). */
static uint16_t le16(v2r_ctx *r, uint32_t at)
{
    return (uint16_t)(rd8(r, at + 1) << 8 | rd8(r, at));
}

/* An address plus a word offset, as ADDA.W adds it (sign-extended). */
static uint32_t plus_word(uint32_t at, uint16_t offset)
{
    return at + (uint32_t)(int32_t)(int16_t)offset;
}

/* The registers a routine keeps on the stack, put back as MOVEM puts them back. */
typedef struct registers {
    uint32_t d[8];
    uint32_t a[7];
} registers;

static registers keep(const v2r_ctx *r)
{
    registers k;

    for (unsigned i = 0; i < 8; ++i) {
        k.d[i] = v2r_d(r, i);
    }
    for (unsigned i = 0; i < 7; ++i) {
        k.a[i] = v2r_a(r, i);
    }
    return k;
}

enum { ALL_REGISTERS = 0x7FFF };

/* The registers of mask (V2R_D0...) put back. */
static void put_back(v2r_ctx *r, const registers *k, unsigned mask)
{
    for (unsigned i = 0; i < 8; ++i) {
        if (mask & (1u << i)) {
            v2r_set_d(r, i, k->d[i]);
        }
    }
    for (unsigned i = 0; i < 7; ++i) {
        if (mask & (1u << (8 + i))) {
            v2r_set_a(r, i, k->a[i]);
        }
    }
}

/* Where one copy works, at run time. */
typedef struct driver {
    const sound_driver *s;
    uint32_t code;   /* code_vars */
    uint32_t tables; /* tables */
    uint32_t vars;   /* vars */
} driver;

static driver locate(v2r_ctx *r, const sound_driver *s)
{
    const driver d = {s, v2r_address(r, s->code_vars), v2r_address(r, s->tables),
                      v2r_address(r, s->vars)};

    return d;
}

static driver driver_of(v2r_ctx *r)
{
    return locate(r, v2r_data(r));
}

/* ---------------------------------------------------------------------------------------------
 * The OPM
 */

/* Where the routines reach the OPM: the copy of its registers (A5) and the chip (A6). */
typedef struct opm {
    uint32_t copy;
    uint32_t port;
} opm;

static opm opm_of_driver(const driver *d)
{
    const opm o = {d->vars + OPM_COPY, OPM_ADDRESS};

    return o;
}

static opm opm_of_registers(const v2r_ctx *r)
{
    const opm o = {v2r_a(r, 5), v2r_a(r, 6)};

    return o;
}

/* A register written; its copy left as it is. */
static void opm_out(v2r_ctx *r, const opm *o, unsigned reg, uint8_t value)
{
    wr8(r, o->port, (uint8_t)reg);
    wr8(r, o->port + 2u, value);
}

/* A register written, and its copy. */
static void opm_set(v2r_ctx *r, const opm *o, unsigned reg, uint8_t value)
{
    wr8(r, o->copy + reg, value);
    opm_out(r, o, reg, value);
}

static uint8_t opm_copy(v2r_ctx *r, const opm *o, unsigned reg)
{
    return rd8(r, o->copy + reg);
}

/* A channel's operators silenced: total level $7F, fastest release, operator by operator. */
static void mute_operators(v2r_ctx *r, const opm *o, unsigned channel)
{
    for (unsigned op = 0; op < OPERATORS; ++op) {
        opm_set(r, o, OPM_TOTAL_LEVEL + OPM_OPERATOR * op + channel, MUTED_LEVEL);
        opm_set(r, o, OPM_RELEASE + OPM_OPERATOR * op + channel, FAST_RELEASE);
    }
}

/* The first carrier of an algorithm: all four operators from 7, the last three from 5... */
static unsigned first_carrier(unsigned algorithm)
{
    return algorithm >= 7 ? 0 : algorithm >= 5 ? 1 : algorithm >= 4 ? 2 : 3;
}

/*
 * Routine: the music silenced. Timers stopped, the sensitivities of channels
 * 0-6 cleared, then channels 6 down to 0 muted and keyed off.
 * Left behind: A5 and A6 on the copy of the OPM registers and the chip (the
 * routines after it use them), D0 = 8, D1 = $60, D7 = $FFFF.
 */
static void silence(v2r_ctx *r, const driver *d)
{
    const opm o = opm_of_driver(d);

    opm_set(r, &o, OPM_TIMER_A_HIGH, 0);
    opm_set(r, &o, OPM_TIMER_A_LOW, 0);
    opm_set(r, &o, OPM_TIMER_B, 0);
    opm_set(r, &o, OPM_TIMERS, 0);
    for (unsigned channel = 0; channel < MUSIC_CHANNELS; ++channel) {
        opm_set(r, &o, OPM_SENSITIVITY + channel, 0);
    }
    for (unsigned channel = MUSIC_CHANNELS; channel-- > 0;) {
        mute_operators(r, &o, channel);
        opm_set(r, &o, OPM_KEY_ON, (uint8_t)channel);
    }
    v2r_set_a(r, 5, o.copy);
    v2r_set_a(r, 6, o.port);
    v2r_set_d(r, 0, OPM_KEY_ON);
    v2r_set_d(r, 1, OPM_TOTAL_LEVEL);
    v2r_set_d(r, 7, 0xFFFF);
}

/* ---------------------------------------------------------------------------------------------
 * ADPCM
 */

/* Both ADPCM outputs off (PPI port C bits 0 and 1 set), the chip stopped. */
static void adpcm_mute(v2r_ctx *r)
{
    wr8(r, PPI_CONTROL, 0x01);
    wr8(r, PPI_CONTROL, 0x03);
    wr8(r, ADPCM_COMMAND, 0x01);
}

static void raise_mask(v2r_ctx *r)
{
    v2r_set_sr(r, (uint16_t)(v2r_sr(r) | SR_MASK_ALL));
}

/* Routine: ADPCM stopped, the chain made to end on the silence. Leaves interrupts masked. */
static void adpcm_reset(v2r_ctx *r, const driver *d)
{
    const uint32_t control = d->vars + OPM_COPY + OPM_CONTROL;

    wr16(r, d->vars + ADPCM_PRIORITY, 0);
    wr16(r, d->vars + CHAIN_END, 0);
    wr32(r, d->tables + CHAIN + 6, d->tables + SILENCE);
    wr8(r, d->vars + ADPCM_STATE, 0);
    wr8(r, d->vars + PPI_BITS, 0x08);
    wr8(r, control, rd8(r, control) & 0x7Fu);
    wr8(r, PPI_CONTROL, 0x0B); /* port C bit 5 set */
    wr8(r, d->vars + ADPCM_STATE, 0);
    adpcm_mute(r);
    raise_mask(r);
    wr8(r, DMAC3_CCR, 0x10); /* the transfer aborted */
}

/*
 * Routine: a sample played (A1, the sample; D1.w, its priority in the low
 * byte, its pan in the high byte or 0 for the sample's own). The sample is
 * not played when a sample of higher priority plays.
 * Left behind: D0.w = the priority, and when played: D0.w = $FFFF, D1 = the
 * OPM's control bits, A0 on the rate table, A1 on the sample's data,
 * interrupts masked.
 */
static void adpcm_play(v2r_ctx *r, const driver *d)
{
    const uint32_t sample = v2r_a(r, 1);
    const uint16_t request = (uint16_t)v2r_d(r, 1);
    const uint16_t priority = request & 0xFFu;
    const uint32_t control_copy = d->vars + OPM_COPY + OPM_CONTROL;
    const uint32_t rate = d->tables + RATES + 2u * rd8(r, sample + 2);
    unsigned pan;
    uint8_t ppi;
    uint8_t control;

    v2r_set_d16(r, 0, priority);
    if ((int16_t)priority < (int16_t)rd16(r, d->vars + ADPCM_PRIORITY) &&
        rd8(r, d->vars + ADPCM_STATE) != 0) {
        return;
    }
    wr16(r, d->vars + ADPCM_PRIORITY, priority);
    pan = request >> 8;
    if (pan == 0) {
        pan = rd8(r, sample + 3);
    }
    ppi = (uint8_t)(rd8(r, d->tables + PANS + (pan & 3u)) | rd8(r, rate));
    wr8(r, d->vars + PPI_BITS, ppi);
    control = (uint8_t)((rd8(r, control_copy) & 0x7Fu) | rd8(r, rate + 1));
    wr8(r, control_copy, control);
    wr8(r, d->tables + CHAIN + 4, rd8(r, sample));
    wr8(r, d->tables + CHAIN + 5, rd8(r, sample + 1));
    wr32(r, d->tables + CHAIN, sample + 4);
    wr8(r, d->vars + ADPCM_STATE, 0);
    adpcm_mute(r);
    raise_mask(r);
    wr8(r, DMAC3_CCR, 0x10);
    /*
     * (The driver waits while the state is negative, just cleared; then a
     * delay loop, twice as long when the voice's clock is 4 MHz.)
     */
    v2r_delay(r, (control & 0x80u) != 0 ? 8u + delay_dbra(0x208) : delay_dbra(0x104));
    wr8(r, d->vars + ADPCM_STATE, 0xFF);
    wr8(r, DMAC3_OCR, 0x3E); /* array chain, bytes, to the device */
    wr8(r, DMAC3_CSR, 0xFF);
    wr32(r, DMAC3_BAR, d->tables + CHAIN);
    wr8(r, OPM_ADDRESS, OPM_CONTROL);
    wr8(r, OPM_DATA, control);
    wr8(r, PPI_PORT_C, ppi);
    wr8(r, DMAC3_CCR, 0x88); /* started, its interrupt on */
    wr8(r, ADPCM_COMMAND, 0x02);
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_d(r, 1, (v2r_d(r, 1) & 0xFFFF0000u) | control);
    v2r_set_a(r, 0, d->tables + RATES);
    v2r_set_a(r, 1, sample + 4);
}

/* Handlers: the end of a transfer, or its error (kept as the state). */
static void adpcm_end(v2r_ctx *r, const driver *d)
{
    raise_mask(r);
    wr8(r, d->vars + ADPCM_STATE, 0);
    adpcm_mute(r);
    wr8(r, DMAC3_CSR, 0xFF);
}

static void adpcm_error(v2r_ctx *r, const driver *d)
{
    raise_mask(r);
    wr8(r, d->vars + ADPCM_STATE, rd8(r, DMAC3_CER));
    adpcm_mute(r);
    wr8(r, DMAC3_CSR, 0xFF);
}

/* ---------------------------------------------------------------------------------------------
 * FM effects (channel 7)
 */

/*
 * Routine: the FM effect stopped, channel 7 muted, the LFO and noise off
 * (A5, A6 on the OPM's copy and chip).
 * Left behind: D0 = $3F, D1.b = the OPM's control bits, D2 = $FFFF.
 */
static void fm_effect_reset(v2r_ctx *r, const driver *d)
{
    const opm o = opm_of_registers(r);
    uint8_t control;

    wr16(r, d->vars + FM_EFFECT_PRIORITY, 0);
    wr16(r, d->vars + FM_EFFECT_ON, 0);
    opm_set(r, &o, OPM_TEST, 0x02);
    opm_set(r, &o, OPM_TEST, 0x00);
    mute_operators(r, &o, EFFECT_CHANNEL);
    opm_set(r, &o, OPM_KEY_ON, EFFECT_CHANNEL);
    opm_set(r, &o, OPM_NOISE, 0);
    opm_set(r, &o, OPM_LFO_FREQUENCY, 0);
    opm_set(r, &o, OPM_LFO_DEPTH, 0x80);
    opm_set(r, &o, OPM_LFO_DEPTH, 0x00);
    control = (uint8_t)(opm_copy(r, &o, OPM_CONTROL) & 0xFCu);
    opm_set(r, &o, OPM_CONTROL, control);
    opm_set(r, &o, OPM_SENSITIVITY + EFFECT_CHANNEL, 0);
    v2r_set_d(r, 0, 0x3F);
    v2r_set_d8(r, 1, control);
    v2r_set_d(r, 2, 0xFFFF);
}

/*
 * Routine: an FM effect started (A1, the effect; D1.w, its priority in the
 * low byte, its pan in the high byte or 0 for the effect's own; A5, A6 on
 * the OPM's copy and chip): its voice on channel 7, then its steps on timer
 * D. Not started when an effect of higher priority plays.
 * Left behind: D0.w = the priority, and when started: D0 = 8, D1.b = the
 * voice's last byte written (bits 8-15 clear), D2 = $FFFF, D5.w = the
 * voice's offset, A0 past the voice's registers, A1 on the effect's steps.
 */
static void fm_effect_start(v2r_ctx *r, const driver *d)
{
    const opm o = opm_of_registers(r);
    const uint32_t effect = v2r_a(r, 1);
    const uint16_t request = (uint16_t)v2r_d(r, 1);
    const uint16_t priority = request & 0xFFu;
    const uint16_t voice_offset = (uint16_t)((rd8(r, effect + 2) & 0x7Fu) << 5);
    uint32_t voice;
    unsigned pan;
    uint8_t last = 0;

    v2r_set_d16(r, 0, priority);
    if ((int16_t)priority < (int16_t)rd16(r, d->vars + FM_EFFECT_PRIORITY) &&
        rd16(r, d->vars + FM_EFFECT_ON) != 0) {
        return;
    }
    wr16(r, d->vars + FM_EFFECT_PRIORITY, priority);
    pan = request >> 8;
    if (pan == 0) {
        pan = rd8(r, effect + 3);
    }
    mute_operators(r, &o, EFFECT_CHANNEL);
    opm_set(r, &o, OPM_KEY_ON, EFFECT_CHANNEL);
    voice = plus_word(rd32(r, d->code + VOICES), voice_offset);
    opm_set(r, &o, OPM_CHANNEL + EFFECT_CHANNEL, (uint8_t)(pan << 6 | (rd8(r, voice) & 0x3Fu)));
    for (unsigned i = 0; i < 6 * OPERATORS; ++i) {
        last = rd8(r, voice + 2 + i);
        opm_set(r, &o, OPM_DETUNE_MULTIPLY + OPM_OPERATOR * i + EFFECT_CHANNEL, last);
    }
    opm_set(r, &o, OPM_TEST, 0x02);
    opm_set(r, &o, OPM_TEST, 0x00);
    opm_set(r, &o, OPM_NOISE, 0);
    wr32(r, d->vars + FM_EFFECT_AT, effect + 4);
    wr8(r, d->vars + TRACK_STATE + S_FM_EFFECT_STEP, 1);
    wr16(r, d->vars + FM_EFFECT_ON, 0xFFFF);
    opm_set(r, &o, OPM_KEY_ON, KEY_ON_ALL | EFFECT_CHANNEL);
    v2r_set_d(r, 0, OPM_KEY_ON);
    v2r_set_d(r, 1, (v2r_d(r, 1) & 0xFFFF0000u) | last);
    v2r_set_d(r, 2, 0xFFFF);
    v2r_set_d16(r, 5, voice_offset);
    v2r_set_a(r, 0, voice + 2 + 6 * OPERATORS);
    v2r_set_a(r, 1, effect + 4);
}

/* Routine: FM effect D0.w (& $7F) of the table started, priority 0 (A5, A6 on the OPM). */
static void effect_number(v2r_ctx *r, const driver *d)
{
    const uint32_t entry = rd32(r, d->code + FM_EFFECTS) + 4u * (v2r_d(r, 0) & 0x7Fu);
    const uint32_t effect = rd32(r, entry);

    if (effect == 0) {
        return;
    }
    v2r_set_a(r, 1, effect);
    v2r_set_d(r, 1, 0);
    fm_effect_start(r, d);
}

/* A step of the FM effect, or its end (timer D). */
static void fm_effect_step(v2r_ctx *r, const driver *d)
{
    const opm o = opm_of_driver(d);
    uint32_t at = rd32(r, d->vars + FM_EFFECT_AT);
    const uint8_t length = rd8(r, at++);
    uint16_t pitch;
    uint8_t offset;

    wr8(r, d->vars + TRACK_STATE + S_FM_EFFECT_STEP, length);
    if (length == 0) {
        wr16(r, d->vars + FM_EFFECT_ON, 0);
        opm_set(r, &o, OPM_KEY_ON, EFFECT_CHANNEL);
        return;
    }
    opm_set(r, &o, OPM_NOISE, rd8(r, at++));
    pitch = (uint16_t)((rd8(r, at) << 8 | rd8(r, at + 1)) << 2);
    at += 2;
    opm_set(r, &o, OPM_KEY_FRACTION + EFFECT_CHANNEL, (uint8_t)pitch);
    opm_set(r, &o, OPM_KEY_CODE + EFFECT_CHANNEL, rd8(r, d->tables + KEY_CODES + (pitch >> 8)));
    opm_set(r, &o, OPM_CONTROL, (uint8_t)((opm_copy(r, &o, OPM_CONTROL) & 0xFCu) | rd8(r, at++)));
    opm_set(r, &o, OPM_LFO_FREQUENCY, rd8(r, at++));
    opm_set(r, &o, OPM_LFO_DEPTH, rd8(r, at++));
    opm_set(r, &o, OPM_LFO_DEPTH, rd8(r, at++));
    opm_set(r, &o, OPM_SENSITIVITY + EFFECT_CHANNEL, rd8(r, at++));
    offset = rd8(r, at++);
    for (unsigned op = first_carrier(opm_copy(r, &o, OPM_CHANNEL + EFFECT_CHANNEL) & 7u);
         op < OPERATORS; ++op) {
        const unsigned reg = OPM_TOTAL_LEVEL + OPM_OPERATOR * op + EFFECT_CHANNEL;

        opm_out(r, &o, reg, (uint8_t)(offset + opm_copy(r, &o, reg)));
    }
    wr32(r, d->vars + FM_EFFECT_AT, at);
}

/* ---------------------------------------------------------------------------------------------
 * A tick of the music
 */

/* What a track's tick works with (the tick handler's registers). */
typedef struct track {
    unsigned channel;   /* D7 */
    unsigned word;      /* D6: twice the channel, for the word arrays */
    uint32_t at;        /* A3: where the track reads */
    uint32_t slot;      /* A4: its data pointer; its order list's 32 and 64 bytes below */
    uint32_t state;     /* A2: TRACK_STATE */
    uint32_t key_codes; /* A1 */
    opm o;              /* A5, A6 */
} track;

static track track_of_registers(const v2r_ctx *r)
{
    track t;

    /* Index registers .w: sign-extended (the game passes 0-7 and 0-14). */
    t.channel = (unsigned)(int32_t)(int16_t)(uint16_t)v2r_d(r, 7);
    t.word = (unsigned)(int32_t)(int16_t)(uint16_t)v2r_d(r, 6);
    t.at = v2r_a(r, 3);
    t.slot = v2r_a(r, 4);
    t.state = v2r_a(r, 2);
    t.key_codes = v2r_a(r, 1);
    t.o = opm_of_registers(r);
    return t;
}

/*
 * A track's next pattern from its order list (order_at: its next entry;
 * order_start: the list). At the end of the list the track stops (false)
 * when songs stop at their end, its reading back on the end of the pattern;
 * or the list starts again from its second entry. Track 0 counts its
 * patterns when counting.
 */
static bool next_pattern(v2r_ctx *r, const driver *d, track *t, uint32_t order_at,
                         uint32_t order_start, bool counting)
{
    for (;;) {
        const uint32_t at = rd32(r, order_at);
        const uint16_t offset = le16(r, at);

        if (offset != END_OF_ORDER) {
            wr32(r, order_at, at + 2);
            t->at = plus_word(rd32(r, d->vars + SONG), offset);
            if (counting) {
                wr32(r, d->code + PATTERN, rd32(r, d->code + PATTERN) + 1u);
            }
            return true;
        }
        if (rd16(r, d->vars + STOP_AT_END) != 0) {
            t->at -= 1;
            return false;
        }
        wr32(r, order_at, rd32(r, order_start) + 2u);
        if (counting) {
            wr32(r, d->code + PATTERN, 1);
        }
    }
}

/* The total levels of a channel's carriers: their levels plus the fade and volume, at most $7F. */
static void carriers_out(v2r_ctx *r, const driver *d, const track *t)
{
    const unsigned algorithm = opm_copy(r, &t->o, OPM_CHANNEL + t->channel) & 7u;

    for (unsigned op = first_carrier(algorithm); op < OPERATORS; ++op) {
        uint16_t level = (uint16_t)(rd8(r, t->state + S_LEVEL + OPM_OPERATOR * op + t->channel) +
                                    rd16(r, d->vars + FADE) + rd16(r, d->vars + VOLUME));

        if (level >= 0x80) {
            level = MAX_LEVEL;
        }
        opm_out(r, &t->o, OPM_TOTAL_LEVEL + OPM_OPERATOR * op + t->channel, (uint8_t)level);
    }
}

/* A channel's pitch out (its note plus its detune), then its key on. */
static void pitch_out(v2r_ctx *r, const track *t)
{
    const uint16_t pitch =
        (uint16_t)((rd16(r, t->state + S_KEY + t->word) + rd16(r, t->state + S_DETUNE + t->word))
                   << 2);

    opm_set(r, &t->o, OPM_KEY_FRACTION + t->channel, (uint8_t)pitch);
    opm_set(r, &t->o, OPM_KEY_CODE + t->channel, rd8(r, t->key_codes + (pitch >> 8)));
    opm_out(r, &t->o, OPM_KEY_ON, (uint8_t)(t->channel | KEY_ON_ALL));
}

/* Event $E0: a voice for the channel, its levels kept for the carriers. */
static void voice_event(v2r_ctx *r, const driver *d, const track *t, uint8_t number)
{
    const unsigned ch = t->channel;
    const uint32_t voice = plus_word(rd32(r, d->code + VOICES), (uint16_t)((number & 0x7Fu) << 5));

    mute_operators(r, &t->o, ch);
    opm_set(r, &t->o, OPM_KEY_ON, (uint8_t)ch);
    opm_set(r, &t->o, OPM_CHANNEL + ch,
            (uint8_t)((rd8(r, voice) & 0x3Fu) | (opm_copy(r, &t->o, OPM_CHANNEL + ch) & 0xC0u)));
    for (unsigned op = 0; op < OPERATORS; ++op) {
        opm_set(r, &t->o, OPM_DETUNE_MULTIPLY + OPM_OPERATOR * op + ch, rd8(r, voice + 2 + op));
    }
    for (unsigned op = 0; op < OPERATORS; ++op) {
        const uint8_t level = rd8(r, voice + 6 + op);

        wr8(r, t->state + S_LEVEL + OPM_OPERATOR * op + ch, level);
        opm_set(r, &t->o, OPM_TOTAL_LEVEL + OPM_OPERATOR * op + ch, level);
    }
    for (unsigned i = 0; i < 4 * OPERATORS; ++i) {
        opm_set(r, &t->o, OPM_ATTACK + OPM_OPERATOR * i + ch, rd8(r, voice + 10 + i));
    }
}

/*
 * Event $E1: the carriers' levels from the table of levels, its column from
 * the volume. Its row was meant to come from each operator's register; the
 * driver indexes the register copy with the event's byte where the channel
 * was meant, and so reads past the copy (in the decoder's template, never
 * changed): the same bytes here.
 */
static void volume_event(v2r_ctx *r, const driver *d, const track *t, uint8_t volume)
{
    const uint8_t column = (uint8_t)(0x0Fu - (volume >> 3));
    const unsigned algorithm = opm_copy(r, &t->o, OPM_CHANNEL + t->channel) & 7u;

    for (unsigned op = first_carrier(algorithm); op < OPERATORS; ++op) {
        const uint8_t row = rd8(r, t->o.copy + OPM_TOTAL_LEVEL + OPM_OPERATOR * op + EVENT_VOLUME);
        const unsigned index = (uint8_t)((row & 0x70u) | column);

        wr8(r, t->state + S_LEVEL + OPM_OPERATOR * op + t->channel,
            rd8(r, d->tables + LEVELS + index));
    }
}

/* Event $E2: the channel's outputs. */
static void pan_event(v2r_ctx *r, const track *t, uint8_t pan)
{
    const unsigned reg = OPM_CHANNEL + t->channel;

    opm_set(r, &t->o, reg, (uint8_t)((opm_copy(r, &t->o, reg) & 0x3Fu) | (uint8_t)(pan << 6)));
}

/*
 * The events of an FM track up to one that lasts; false when the track
 * stopped at the end of its order list (keyed off).
 */
static bool fm_events(v2r_ctx *r, const driver *d, track *t)
{
    const unsigned ch = t->channel;
    const uint32_t duration = t->state + S_DURATION + ch;
    const uint32_t gate = t->state + S_GATE + ch;

    for (;;) {
        const uint8_t event = rd8(r, t->at++);
        uint8_t length;
        uint8_t value;

        if (event == END_OF_PATTERN) {
            if (!next_pattern(r, d, t, t->slot - 0x20, t->slot - 0x40, ch == 0)) {
                wr8(r, duration, 1); /* ($FF, then 1) */
                opm_out(r, &t->o, OPM_KEY_ON, (uint8_t)ch);
                if (ch == 0) {
                    wr32(r, d->code + PATTERN, 0);
                }
                return false;
            }
            continue;
        }
        length = rd8(r, t->at++);
        value = rd8(r, t->at++);
        switch (event) {
        case EVENT_VOICE:
            voice_event(r, d, t, value);
            break;
        case EVENT_VOLUME:
            volume_event(r, d, t, value);
            break;
        case EVENT_PAN:
            pan_event(r, t, value);
            break;
        case EVENT_DETUNE:
            wr16(r, t->state + S_DETUNE + t->word, (uint16_t)((rd8(r, t->at++) << 8 | value) << 1));
            wr8(r, duration, length);
            if (length == 0) {
                continue;
            }
            wr8(r, gate, NO_GATE);
            pitch_out(r, t);
            return true;
        default:
            if (length == 0) {
                continue;
            }
            if (value == 0) { /* a rest */
                wr8(r, duration, length);
                wr8(r, gate, NO_GATE);
                opm_out(r, &t->o, OPM_KEY_ON, (uint8_t)ch);
                return true;
            }
            wr16(r, t->state + S_KEY + t->word,
                 (uint16_t)((((event >> 4) * 12u + (event & 0x0Fu)) << 6) + 5u));
            wr8(r, gate, value);
            wr8(r, duration, length);
            pitch_out(r, t);
            return true;
        }
        /* Voice, volume, pan: they last as long as their length says. */
        wr8(r, duration, length);
        if (length != 0) {
            wr8(r, gate, NO_GATE);
            return true;
        }
    }
}

/* A tick of an FM track: its next events when its event ends, its key off, its carriers' levels. */
static void fm_track_tick(v2r_ctx *r, const driver *d, track *t)
{
    if (decrement8(r, t->state + S_DURATION + t->channel) == 0) {
        if (!fm_events(r, d, t)) {
            return;
        }
    } else if (decrement8(r, t->state + S_GATE + t->channel) == 0) {
        opm_out(r, &t->o, OPM_KEY_ON, (uint8_t)t->channel);
    }
    carriers_out(r, d, t);
}

/* A tick of the rhythm track: at each of its notes, its sample. */
static void rhythm_track_tick(v2r_ctx *r, const driver *d, track *t)
{
    const uint32_t duration = t->state + S_DURATION + t->channel;
    const uint32_t gate = t->state + S_GATE + t->channel;

    if (decrement8(r, duration) != 0) {
        return;
    }
    for (;;) {
        const uint8_t event = rd8(r, t->at++);
        uint8_t length;
        uint8_t value;

        if (event == END_OF_PATTERN) {
            if (!next_pattern(r, d, t, t->slot - 0x20, t->slot - 0x40, false)) {
                wr8(r, duration, 1); /* ($FF, then 1) */
                return;
            }
            continue;
        }
        length = rd8(r, t->at++);
        value = rd8(r, t->at++);
        switch (event) {
        case EVENT_VOICE:
            wr16(r, d->vars + RHYTHM_SAMPLE, value & 0x7Fu);
            break;
        case EVENT_VOLUME:
            break;
        case EVENT_PAN:
            wr16(r, d->vars + RHYTHM_REQUEST, (uint16_t)(value << 8));
            break;
        case EVENT_DETUNE:
            ++t->at;
            break;
        default: {
            uint32_t sample;

            if (length == 0) {
                continue;
            }
            if (value == 0) {
                wr8(r, duration, length);
                wr8(r, gate, NO_GATE);
                return;
            }
            wr8(r, gate, value);
            wr8(r, duration, length);
            sample = rd32(r, rd32(r, d->code + SAMPLES) +
                                 4u * (rd16(r, d->vars + RHYTHM_SAMPLE) & 0x7Fu));
            if (sample != 0) {
                v2r_set_a(r, 1, sample);
                v2r_set_d16(r, 1, rd16(r, d->vars + RHYTHM_REQUEST));
                adpcm_play(r, d);
            }
            return;
        }
        }
        wr8(r, duration, length);
        if (length != 0) {
            wr8(r, gate, NO_GATE);
            return;
        }
    }
}

/* A tick of the effect track: at each of its events, an FM effect (numbers 1 to $80). */
static void effect_track_tick(v2r_ctx *r, const driver *d, track *t)
{
    const uint32_t duration = d->vars + TRACK_STATE + S_EFFECT_DURATION;

    if (decrement8(r, duration) != 0) {
        return;
    }
    for (;;) {
        const uint8_t effect = rd8(r, t->at++);

        if (effect == END_OF_PATTERN) {
            if (!next_pattern(r, d, t, d->vars + EFFECT_ORDER_AT, d->vars + EFFECT_ORDER_START,
                              false)) {
                wr8(r, duration, 0xFF);
                return;
            }
            continue;
        }
        wr8(r, duration, rd8(r, t->at++));
        if ((int8_t)(uint8_t)(effect - 1u) >= 0) {
            v2r_set_d(r, 0, (uint8_t)(effect - 1u));
            effect_number(r, d);
        }
        return;
    }
}

/* Handler: a tick of the music (OPM timer B). */
static void tick(v2r_ctx *r, const driver *d)
{
    const registers kept = keep(r);
    track t;
    /* The tracks' state kept in registers and decoded bit by bit: more work between accesses. */
    const unsigned cost = v2r_access_cost(r, 26);

    t.state = d->vars + TRACK_STATE;
    t.key_codes = d->tables + KEY_CODES;
    t.o = opm_of_driver(d);
    v2r_set_a(r, 5, t.o.copy);
    v2r_set_a(r, 6, t.o.port);
    for (unsigned track_number = 0; track_number < TRACKS; ++track_number) {
        if (track_number == MUSIC_CHANNELS && rd16(r, d->vars + FADE) > 0x10) {
            break; /* deep in a fade: no rhythm, no effects */
        }
        t.channel = track_number;
        t.word = 2 * track_number;
        t.slot = d->vars + DATA + 4 * track_number;
        t.at = rd32(r, t.slot);
        if (t.at != 0) {
            if (track_number < MUSIC_CHANNELS) {
                fm_track_tick(r, d, &t);
            } else {
                rhythm_track_tick(r, d, &t);
            }
            wr32(r, t.slot, t.at);
        }
        if (track_number == TRACKS - 1) {
            t.at = rd32(r, d->vars + EFFECT_DATA);
            if (t.at != 0) {
                effect_track_tick(r, d, &t);
                wr32(r, d->vars + EFFECT_DATA, t.at);
            }
        }
    }
    opm_out(r, &t.o, OPM_TIMERS, opm_copy(r, &t.o, OPM_TIMERS)); /* the timer's flag reset */
    wr16(r, d->vars + TIMER_TICKS, (uint16_t)(rd16(r, d->vars + TIMER_TICKS) + 1u));
    wr32(r, d->code + TICKS, rd32(r, d->code + TICKS) + 1u);
    put_back(r, &kept, ALL_REGISTERS);
    v2r_access_cost(r, cost);
}

/*
 * Handler: timer D. Every fifth interrupt it looks whether the OPM's timer
 * still ticks while a song plays, and starts it again if not; it steps the
 * fade, and the FM effect.
 */
static void timer_d(v2r_ctx *r, const driver *d)
{
    if ((int16_t)decrement16(r, d->vars + WATCH) < 0) {
        if (rd16(r, d->vars + TIMER_TICKS) == 0 && (int16_t)rd16(r, d->vars + PLAYING) < 0) {
            wr8(r, OPM_ADDRESS, OPM_TIMERS);
            wr8(r, OPM_DATA, TIMERS_RUN);
        }
        wr16(r, d->vars + TIMER_TICKS, 0);
        wr16(r, d->vars + WATCH, 4);
    }
    if (rd16(r, d->vars + FADE_SPEED) != 0 && decrement16(r, d->vars + FADE_COUNT) == 0) {
        wr16(r, d->vars + FADE_COUNT, rd16(r, d->vars + FADE_SPEED));
        if (rd16(r, d->vars + FADE) != MAX_LEVEL) {
            wr16(r, d->vars + FADE, (uint16_t)(rd16(r, d->vars + FADE) + 1u));
        }
    }
    if (rd16(r, d->vars + FM_EFFECT_ON) != 0 &&
        decrement8(r, d->vars + TRACK_STATE + S_FM_EFFECT_STEP) == 0) {
        fm_effect_step(r, d);
    }
}

/* Routine: a tick of an FM track (the tick handler's registers; A3 left where it reads next). */
static void fm_tick_routine(v2r_ctx *r)
{
    const driver d = driver_of(r);
    track t = track_of_registers(r);

    fm_track_tick(r, &d, &t);
    v2r_set_a(r, 3, t.at);
}

static void rhythm_tick_routine(v2r_ctx *r)
{
    const driver d = driver_of(r);
    track t = track_of_registers(r);

    rhythm_track_tick(r, &d, &t);
    v2r_set_a(r, 3, t.at);
}

static void effect_tick_routine(v2r_ctx *r)
{
    const driver d = driver_of(r);
    track t = track_of_registers(r);

    effect_track_tick(r, &d, &t);
    v2r_set_a(r, 3, t.at);
}

/* ---------------------------------------------------------------------------------------------
 * Commands
 */

/* The music stopped: no track reads, no fade, counters cleared. */
static void music_stop(v2r_ctx *r, const driver *d)
{
    for (unsigned t = 0; t < TRACKS; ++t) {
        wr32(r, d->vars + DATA + 4 * t, 0);
    }
    wr32(r, d->vars + EFFECT_DATA, 0);
    wr16(r, d->vars + FADE, 0);
    wr16(r, d->vars + FADE_SPEED, 0);
    wr16(r, d->vars + FADE_COUNT, 0);
    wr16(r, d->vars + TIMER_TICKS, 0);
    wr16(r, d->vars + WATCH, 0);
    wr32(r, d->code + TICKS, 0);
    wr16(r, d->vars + PLAYING, 0);
    wr32(r, d->code + PATTERN, 1);
}

/* A track's order list and first pattern, from its entry in the song's header. */
static void start_track(v2r_ctx *r, uint32_t song, uint32_t entry, uint32_t start, uint32_t at,
                        uint32_t data)
{
    const uint32_t order = plus_word(song, le16(r, entry + 2));

    wr32(r, start, order);
    wr32(r, at, order + 2);
    wr32(r, data, plus_word(song, le16(r, order)));
}

/*
 * Command $00-$FF: the music silenced, then song D0 of the song data
 * started ($FF, or a song that is not there: the music stopped).
 * Left in D0: $14 when started; 0 for a song of tempo 0; $FF, or the songs
 * left to pass over, when stopped.
 */
static void song_command(v2r_ctx *r, const driver *d)
{
    const opm o = opm_of_driver(d);
    uint16_t number;
    uint32_t song;
    uint8_t tempo;

    silence(r, d);
    number = rd16(r, d->vars + LAST_COMMAND);
    v2r_set_d16(r, 0, number);
    song = rd32(r, d->code + SONGS);
    if (number == 0xFF) {
        music_stop(r, d);
        return;
    }
    for (; number != 0; --number) {
        if (rd8(r, song) != 0 || rd8(r, song + 1) != 'B') {
            v2r_set_d16(r, 0, number);
            music_stop(r, d);
            return;
        }
        song = plus_word(song, le16(r, song + 2));
    }
    wr32(r, d->vars + SONG, song);
    tempo = rd8(r, song + 0x16);
    v2r_set_d(r, 0, tempo);
    if (tempo == 0) {
        return;
    }
    opm_set(r, &o, OPM_TIMER_B, (uint8_t)(0x100u - 0x1312u / tempo));
    wr16(r, d->vars + SONG_BYTE, rd8(r, song + 0x17));
    for (unsigned t = 0; t < TRACKS; ++t) {
        const uint32_t entry = song + 0x1E + 4 * t;

        wr32(r, d->vars + ORDER_START + 4 * t, 0);
        wr32(r, d->vars + ORDER_AT + 4 * t, 0);
        wr32(r, d->vars + DATA + 4 * t, 0);
        if (rd8(r, entry) == 1) {
            opm_set(r, &o, OPM_CHANNEL + t, (uint8_t)(rd8(r, entry + 1) << 6));
            start_track(r, song, entry, d->vars + ORDER_START + 4 * t, d->vars + ORDER_AT + 4 * t,
                        d->vars + DATA + 4 * t);
        }
    }
    wr32(r, d->vars + EFFECT_ORDER_START, 0);
    wr32(r, d->vars + EFFECT_ORDER_AT, 0);
    wr32(r, d->vars + EFFECT_DATA, 0);
    if (rd8(r, song + 0x1E + 4 * TRACKS) == 1) {
        start_track(r, song, song + 0x1E + 4 * TRACKS, d->vars + EFFECT_ORDER_START,
                    d->vars + EFFECT_ORDER_AT, d->vars + EFFECT_DATA);
    }
    for (unsigned t = 0; t < TRACKS; ++t) {
        const uint32_t state = d->vars + TRACK_STATE;

        wr8(r, state + S_DURATION + t, 1);
        wr8(r, state + S_GATE + t, 0);
        wr16(r, state + S_DETUNE + 2 * t, 0);
        for (unsigned op = 0; op < OPERATORS; ++op) {
            wr8(r, state + S_LEVEL + OPM_OPERATOR * op + t, 0);
        }
    }
    wr8(r, d->vars + TRACK_STATE + S_EFFECT_DURATION, 1);
    wr16(r, d->vars + RHYTHM_SAMPLE, 0);
    wr16(r, d->vars + RHYTHM_REQUEST, 0x0300);
    wr16(r, d->vars + FADE, 0);
    wr16(r, d->vars + FADE_SPEED, 0);
    wr16(r, d->vars + FADE_COUNT, 0);
    wr16(r, d->vars + TIMER_TICKS, 0);
    wr16(r, d->vars + WATCH, 0);
    wr32(r, d->code + TICKS, 0);
    wr16(r, d->vars + PLAYING, 0xFFFF);
    wr32(r, d->code + PATTERN, 1);
    opm_set(r, &o, OPM_TIMERS, TIMERS_RUN);
    v2r_set_d(r, 0, OPM_TIMERS);
}

/* Commands $1xx and $3xx: sample D0 & $7F of a table played (D1, as adpcm_play). D0 = the sample.
 */
static void sample_command(v2r_ctx *r, const driver *d, unsigned table)
{
    const uint32_t entry = rd32(r, d->code + table) + 4u * (v2r_d(r, 0) & 0x7Fu);
    const uint32_t sample = rd32(r, entry);

    v2r_set_d(r, 0, sample);
    if (sample != 0) {
        v2r_set_a(r, 1, sample);
        adpcm_play(r, d);
    }
}

/* Command $2xx: FM effect D0 & $7F started (D1, as fm_effect_start). D0 = the effect. */
static void fm_effect_command(v2r_ctx *r, const driver *d)
{
    const uint32_t entry = rd32(r, d->code + FM_EFFECTS) + 4u * (v2r_d(r, 0) & 0x7Fu);
    const uint32_t effect = rd32(r, entry);
    const opm o = opm_of_driver(d);

    v2r_set_d(r, 0, effect);
    if (effect != 0) {
        v2r_set_a(r, 1, effect);
        v2r_set_a(r, 5, o.copy);
        v2r_set_a(r, 6, o.port);
        fm_effect_start(r, d);
    }
}

/* The functions (D0 < 0). Each is a routine of its own, called with D0.w = 4 x its number. */

static void nothing(v2r_ctx *r, const driver *d)
{
    (void)r;
    (void)d;
}

/* -18: D0 = the ticks of the music. */
static void get_ticks(v2r_ctx *r, const driver *d)
{
    v2r_set_d(r, 0, rd32(r, d->code + TICKS));
}

/* -17: the volume (D1.w & $7F), left in D1.w. */
static void set_volume(v2r_ctx *r, const driver *d)
{
    const uint16_t volume = (uint16_t)(v2r_d(r, 1) & 0x7Fu);

    v2r_set_d16(r, 1, volume);
    wr16(r, d->vars + VOLUME, volume);
}

/*
 * -16, -15: the OPM's CT2 output cleared or set. Through the caller's A5 and
 * A6, which the TRAP #0 handler does not set (never used by the game).
 * Left behind: D0 = $1B, D1.b = the control bits.
 */
static void set_ct2(v2r_ctx *r, bool on)
{
    const opm o = opm_of_registers(r);
    const uint8_t control =
        (uint8_t)(on ? opm_copy(r, &o, OPM_CONTROL) | 0x40u : opm_copy(r, &o, OPM_CONTROL) & 0xBFu);

    opm_set(r, &o, OPM_CONTROL, control);
    v2r_set_d(r, 0, OPM_CONTROL);
    v2r_set_d8(r, 1, control);
}

static void ct2_off(v2r_ctx *r, const driver *d)
{
    (void)d;
    set_ct2(r, false);
}

static void ct2_on(v2r_ctx *r, const driver *d)
{
    (void)d;
    set_ct2(r, true);
}

/* -12: D1.b negative: nothing chained after the samples, else the silence (D1.w extended). */
static void set_chain_end(v2r_ctx *r, const driver *d)
{
    const uint16_t flag = (uint16_t)(int16_t)(int8_t)(uint8_t)v2r_d(r, 1);

    v2r_set_d16(r, 1, flag);
    wr16(r, d->vars + CHAIN_END, flag);
    wr32(r, d->tables + CHAIN + 6, (int16_t)flag < 0 ? 0 : d->tables + SILENCE);
}

/* -11: a fade, one step every D1.w timer D interrupts. */
static void set_fade(v2r_ctx *r, const driver *d)
{
    wr16(r, d->vars + FADE_SPEED, (uint16_t)v2r_d(r, 1));
    wr16(r, d->vars + FADE_COUNT, (uint16_t)v2r_d(r, 1));
}

/* -8: whether songs stop at their end (D1.b, extended into D1.w). */
static void set_stop_at_end(v2r_ctx *r, const driver *d)
{
    const uint16_t flag = (uint16_t)(int16_t)(int8_t)(uint8_t)v2r_d(r, 1);

    v2r_set_d16(r, 1, flag);
    wr16(r, d->vars + STOP_AT_END, flag);
}

/* -7 to -3: a table given (A1), the previous one left in D0. */
static void set_table(v2r_ctx *r, const driver *d, unsigned table)
{
    v2r_set_d(r, 0, rd32(r, d->code + table));
    wr32(r, d->code + table, v2r_a(r, 1));
}

static void set_voices(v2r_ctx *r, const driver *d)
{
    set_table(r, d, VOICES);
}

static void set_adpcm_effects(v2r_ctx *r, const driver *d)
{
    set_table(r, d, ADPCM_EFFECTS);
}

static void set_fm_effects(v2r_ctx *r, const driver *d)
{
    set_table(r, d, FM_EFFECTS);
}

static void set_samples(v2r_ctx *r, const driver *d)
{
    set_table(r, d, SAMPLES);
}

static void set_songs(v2r_ctx *r, const driver *d)
{
    set_table(r, d, SONGS);
}

/* -2: D0 = -1 while a sample plays, else 0. */
static void get_adpcm_state(v2r_ctx *r, const driver *d)
{
    v2r_set_d(r, 0, (int8_t)rd8(r, d->vars + ADPCM_STATE) < 0 ? 0xFFFFFFFFu : 0);
}

/* -1: D0 = the pattern track 0 is at. */
static void get_pattern(v2r_ctx *r, const driver *d)
{
    v2r_set_d(r, 0, rd32(r, d->code + PATTERN));
}

/*
 * Routine: the driver installed. Silence, the DMA channel prepared, ADPCM
 * and the FM effect reset; the vectors it takes kept, its handlers set for
 * the DMA, timer D (IOCS _TIMERDST), the OPM (IOCS _OPMINTST) and TRAP #0;
 * songs loop, music volume 0. The status register is put back.
 */
static void install(v2r_ctx *r, const driver *d)
{
    const sound_driver_code *code = &d->s->code;
    static const uint32_t vectors[5] = {VECTOR_DMA_END, VECTOR_DMA_ERROR, VECTOR_TIMER_D,
                                        VECTOR_OPM, VECTOR_TRAP0};
    const uint16_t sr = v2r_sr(r);

    raise_mask(r);
    silence(r, d);
    wr16(r, DMAC3_MTC, 0x000F);
    wr32(r, DMAC3_DAR, ADPCM_DATA);
    wr32(r, DMAC3_BTC, 0x10); /* a long: the base address's high word too */
    adpcm_reset(r, d);
    fm_effect_reset(r, d);
    for (unsigned i = 0; i < 5; ++i) {
        wr32(r, d->code + SAVED_VECTORS + 4 * i, rd32(r, vectors[i]));
    }
    wr32(r, VECTOR_DMA_END, v2r_address(r, code->adpcm_end));
    wr32(r, VECTOR_DMA_ERROR, v2r_address(r, code->adpcm_error));
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, IOCS_TIMERDST);
    v2r_set_a(r, 1, v2r_address(r, code->timer_d));
    v2r_set_d16(r, 1, TIMER_D_SETTING);
    v2r_iocs(r, IOCS_TIMERDST);
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, IOCS_OPMINTST);
    v2r_set_a(r, 1, v2r_address(r, code->tick));
    v2r_iocs(r, IOCS_OPMINTST);
    wr32(r, VECTOR_TRAP0, v2r_address(r, code->command));
    wr16(r, d->vars + STOP_AT_END, 0);
    wr16(r, d->vars + VOLUME, 0);
    v2r_set_sr(r, sr);
}

/*
 * -9: the driver released: silence, ADPCM and the FM effect reset, the
 * vectors and handlers it took given back (the timer and OPM handlers by
 * the IOCS when they are addresses: their high byte clear). The OPM's vector
 * goes back to TRAP #11's place, as in the driver. Leaves interrupts masked.
 */
static void release(v2r_ctx *r, const driver *d)
{
    const uint32_t saved = d->code + SAVED_VECTORS;
    uint32_t vector;

    raise_mask(r);
    silence(r, d);
    adpcm_reset(r, d);
    fm_effect_reset(r, d);
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, IOCS_TIMERDST);
    vector = rd32(r, saved + 8);
    wr32(r, VECTOR_TIMER_D, vector);
    v2r_set_d(r, 0, vector & 0xFF000000u);
    if ((vector & 0xFF000000u) == 0) {
        v2r_set_a(r, 1, vector);
        v2r_set_d16(r, 1, TIMER_D_SETTING);
        v2r_iocs(r, IOCS_TIMERDST);
    }
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, IOCS_OPMINTST);
    vector = rd32(r, saved + 12);
    wr32(r, VECTOR_TRAP11, vector);
    v2r_set_d(r, 0, vector & 0xFF000000u);
    if ((vector & 0xFF000000u) == 0) {
        v2r_set_a(r, 1, vector);
        v2r_iocs(r, IOCS_OPMINTST);
    }
    wr32(r, VECTOR_DMA_END, rd32(r, saved + 0));
    wr32(r, VECTOR_DMA_ERROR, rd32(r, saved + 4));
    wr32(r, VECTOR_TRAP0, rd32(r, saved + 16));
}

static void (*const k_functions[32])(v2r_ctx *r, const driver *d) = {
    nothing,         nothing,    nothing,           nothing,        nothing,     nothing,
    nothing,         nothing,    nothing,           nothing,        nothing,     nothing,
    nothing,         nothing,    get_ticks,         set_volume,     ct2_off,     ct2_on,
    nothing,         nothing,    set_chain_end,     set_fade,       adpcm_play,  release,
    set_stop_at_end, set_voices, set_adpcm_effects, set_fm_effects, set_samples, set_songs,
    get_adpcm_state, get_pattern};

/*
 * Handler: a command (sound.h). D0 and D1 kept as the last command; D0 left
 * as the command leaves it, the other registers kept.
 */
static void command(v2r_ctx *r, const driver *d)
{
    const registers kept = keep(r);
    const uint16_t number = (uint16_t)v2r_d(r, 0);

    wr16(r, d->vars + LAST_COMMAND, number);
    wr16(r, d->vars + LAST_ARGUMENT, (uint16_t)v2r_d(r, 1));
    if ((int16_t)number < 0) {
        const unsigned function = number & 31u;

        v2r_set_d16(r, 0, (uint16_t)(function << 2));
        k_functions[function](r, d);
    } else if (number < 0x100) {
        song_command(r, d);
    } else if (number < 0x200) {
        sample_command(r, d, SAMPLES);
    } else if (number < 0x300) {
        fm_effect_command(r, d);
    } else if (number < 0x400) {
        sample_command(r, d, ADPCM_EFFECTS);
    }
    put_back(r, &kept, ALL_REGISTERS & ~(unsigned)V2R_D0);
}

/* ---------------------------------------------------------------------------------------------
 * Around the core
 */

static uint32_t be32_bytes(v2r_ctx *r, uint32_t at)
{
    uint32_t value = 0;

    for (unsigned i = 0; i < 4; ++i) {
        value = value << 8 | rd8(r, at + i);
    }
    return value;
}

/*
 * A music by number (D0.w): its loop flag and volume, from the table of
 * titles, given to the core (functions -8 and -17); unless the music is
 * muted, its song unpacked from the archive into the song buffer and the
 * buffer's first song started. The core is reached by TRAP #trap.
 * D0 is left as the core leaves it (the music's number in its low word when
 * muted), A0 on the title; the other registers are kept.
 */
static void music_by_number(v2r_ctx *r, const sound_driver *s, unsigned trap)
{
    const registers kept = keep(r);
    const uint16_t number = (uint16_t)v2r_d(r, 0);
    const uint32_t title = plus_word(v2r_address(r, s->titles), (uint16_t)(number * TITLE_SIZE));

    v2r_set_d16(r, 1, rd16(r, title));
    v2r_set_d(r, 0, (uint32_t)-8);
    v2r_trap(r, trap);
    v2r_set_d16(r, 1, rd16(r, title + 2));
    v2r_set_d(r, 0, (uint32_t)-17);
    v2r_trap(r, trap);
    v2r_set_a(r, 0, title + 4);
    v2r_set_d16(r, 0, number);
    if (s->mute == 0 || rd16(r, v2r_address(r, s->mute)) == 0) {
        uint32_t packed = v2r_address(r, s->archive);

        for (uint16_t n = number; n != 0; --n) {
            packed += 8u + be32_bytes(r, packed);
        }
        v2r_set_a(r, 1, packed);
        v2r_set_a(r, 2, v2r_address(r, s->song_buffer));
        lzss_unpack(r, s->lzss);
        v2r_set_d(r, 0, 0);
        v2r_set_d(r, 1, 0);
        v2r_trap(r, trap);
    }
    put_back(r, &kept, ALL_REGISTERS & ~(unsigned)(V2R_D0 | V2R_A0));
}

/*
 * Handler (SND_XDRV): TRAP #0. D0.w $00-$21: a music by number; $22-$FF:
 * the core's song 1; $7Fxx: the music muted or not (D1.w; D0.w is left with
 * its bytes swapped); anything else passed to the core (TRAP #1).
 */
static void outer(v2r_ctx *r)
{
    const sound_driver *s = v2r_data(r);
    const uint16_t number = (uint16_t)v2r_d(r, 0);

    if ((number >> 8) == 0) {
        if (number > LAST_MUSIC) {
            v2r_set_d(r, 0, 1);
            v2r_trap(r, 1);
            return;
        }
        music_by_number(r, s, 1);
    } else if ((number >> 8) == 0x7F) {
        v2r_set_d16(r, 0, (uint16_t)(number >> 8 | number << 8));
        wr16(r, v2r_address(r, s->mute), (uint16_t)v2r_d(r, 1));
    } else {
        v2r_trap(r, 1);
    }
}

/* Routine (ENDING): a music by number, the core at TRAP #0. */
static void music_start(v2r_ctx *r)
{
    music_by_number(r, v2r_data(r), 0);
}

/* Routine (ENDING): D0 = the pattern of the music (TRAP #0, function -1). */
static void pattern_read(v2r_ctx *r)
{
    v2r_set_d(r, 0, 0xFFFFFFFFu);
    v2r_trap(r, 0);
}

/*
 * Routine: the table of pointers before a file just read (A1), from $200
 * bytes before it: one long per entry of the file, each entry starting with
 * its size (a big-endian word, 4 bytes of header not counted), zeros after
 * the last one.
 * Left behind: A0 = A1, A2 = the end of the file, A3 on the last entry, D0
 * where an entry after it would start.
 */
static void entry_table(v2r_ctx *r)
{
    const sound_driver *s = v2r_data(r);
    const uint32_t file = v2r_a(r, 1);
    const uint32_t end = file + rd32(r, v2r_address(r, s->file_size));
    uint32_t slot = file - 0x200;
    uint32_t entry = file;

    while (slot != file) {
        v2r_set_a(r, 3, entry);
        wr32(r, slot, entry);
        slot += 4;
        entry += (uint32_t)(rd8(r, entry) << 8 | rd8(r, entry + 1)) + 4u;
        if (entry >= end) {
            for (; slot != file; slot += 4) {
                wr32(r, slot, 0);
            }
        }
    }
    v2r_set_d(r, 0, entry);
    v2r_set_a(r, 0, slot);
    v2r_set_a(r, 2, end);
}

/* ---------------------------------------------------------------------------------------------
 * The routines
 */

#define WITH_DRIVER(fn)                                                                            \
    static void fn##_routine(v2r_ctx *r)                                                           \
    {                                                                                              \
        const driver d = driver_of(r);                                                             \
        fn(r, &d);                                                                                 \
    }

WITH_DRIVER(install)
WITH_DRIVER(command)
WITH_DRIVER(nothing)
WITH_DRIVER(get_ticks)
WITH_DRIVER(set_volume)
WITH_DRIVER(ct2_off)
WITH_DRIVER(ct2_on)
WITH_DRIVER(set_chain_end)
WITH_DRIVER(set_fade)
WITH_DRIVER(release)
WITH_DRIVER(set_stop_at_end)
WITH_DRIVER(set_voices)
WITH_DRIVER(set_adpcm_effects)
WITH_DRIVER(set_fm_effects)
WITH_DRIVER(set_samples)
WITH_DRIVER(set_songs)
WITH_DRIVER(get_adpcm_state)
WITH_DRIVER(get_pattern)
WITH_DRIVER(silence)
WITH_DRIVER(tick)
WITH_DRIVER(effect_number)
WITH_DRIVER(fm_effect_reset)
WITH_DRIVER(fm_effect_start)
WITH_DRIVER(timer_d)
WITH_DRIVER(adpcm_reset)
WITH_DRIVER(adpcm_play)
WITH_DRIVER(adpcm_end)
WITH_DRIVER(adpcm_error)

/*
 * The ticks of the tracks and the effect started by the effect track are
 * called by the tick handler alone, which reads none of the registers they
 * change but A3 and puts them all back before its RTE: those are scratch.
 */
enum {
    TRACK_SCRATCH = V2R_D0 | V2R_D1 | V2R_D2 | V2R_D4 | V2R_D5 | V2R_A0 | V2R_A1,
    EFFECT_SCRATCH = V2R_D0 | V2R_D1 | V2R_D2 | V2R_D5 | V2R_A0 | V2R_A1
};

typedef struct driver_routine {
    size_t entry; /* in sound_driver_code */
    void (*run)(v2r_ctx *r);
    const char *name;
    uint16_t scratch;
    bool handler;
} driver_routine;

#define CODE(field) offsetof(sound_driver_code, field)

static const driver_routine k_routines[] = {
    {CODE(install), install_routine, "sound_install", 0, false},
    {CODE(command), command_routine, "sound_command", 0, true},
    {CODE(nothing[0]), nothing_routine, "sound_nothing", 0, false},
    {CODE(nothing[1]), nothing_routine, "sound_nothing", 0, false},
    {CODE(nothing[2]), nothing_routine, "sound_nothing", 0, false},
    {CODE(get_ticks), get_ticks_routine, "sound_get_ticks", 0, false},
    {CODE(set_volume), set_volume_routine, "sound_set_volume", 0, false},
    {CODE(ct2_off), ct2_off_routine, "sound_ct2_off", 0, false},
    {CODE(ct2_on), ct2_on_routine, "sound_ct2_on", 0, false},
    {CODE(set_chain_end), set_chain_end_routine, "sound_set_chain_end", 0, false},
    {CODE(set_fade), set_fade_routine, "sound_set_fade", 0, false},
    {CODE(release), release_routine, "sound_release", 0, false},
    {CODE(set_stop_at_end), set_stop_at_end_routine, "sound_set_stop_at_end", 0, false},
    {CODE(set_voices), set_voices_routine, "sound_set_voices", 0, false},
    {CODE(set_adpcm_effects), set_adpcm_effects_routine, "sound_set_adpcm_effects", 0, false},
    {CODE(set_fm_effects), set_fm_effects_routine, "sound_set_fm_effects", 0, false},
    {CODE(set_samples), set_samples_routine, "sound_set_samples", 0, false},
    {CODE(set_songs), set_songs_routine, "sound_set_songs", 0, false},
    {CODE(get_adpcm_state), get_adpcm_state_routine, "sound_get_adpcm_state", 0, false},
    {CODE(get_pattern), get_pattern_routine, "sound_get_pattern", 0, false},
    {CODE(silence), silence_routine, "sound_silence", 0, false},
    {CODE(tick), tick_routine, "sound_tick", 0, true},
    {CODE(fm_tick), fm_tick_routine, "sound_fm_tick", TRACK_SCRATCH, false},
    {CODE(rhythm_tick), rhythm_tick_routine, "sound_rhythm_tick", TRACK_SCRATCH, false},
    {CODE(effect_tick), effect_tick_routine, "sound_effect_tick", TRACK_SCRATCH, false},
    {CODE(effect_number), effect_number_routine, "sound_effect_number", EFFECT_SCRATCH, false},
    {CODE(fm_effect_reset), fm_effect_reset_routine, "sound_fm_effect_reset", 0, false},
    {CODE(fm_effect_start), fm_effect_start_routine, "sound_fm_effect_start", 0, false},
    {CODE(timer_d), timer_d_routine, "sound_timer_d", 0, true},
    {CODE(adpcm_reset), adpcm_reset_routine, "sound_adpcm_reset", 0, false},
    {CODE(adpcm_play), adpcm_play_routine, "sound_adpcm_play", 0, false},
    {CODE(adpcm_end), adpcm_end_routine, "sound_adpcm_end", 0, true},
    {CODE(adpcm_error), adpcm_error_routine, "sound_adpcm_error", 0, true},
    {CODE(outer), outer, "sound_outer", 0, true},
    {CODE(music_start), music_start, "sound_music_start", 0, false},
    {CODE(pattern_read), pattern_read, "sound_pattern_read", 0, false},
    {CODE(entry_table), entry_table, "sound_entry_table", 0, false},
};

size_t v2_sound_driver_routines(v2r_routine *out, const char *module, const sound_driver *s)
{
    size_t n = 0;

    for (size_t i = 0; i < sizeof k_routines / sizeof k_routines[0]; ++i) {
        const driver_routine *routine = &k_routines[i];
        uint32_t entry;

        memcpy(&entry, (const char *)&s->code + routine->entry, sizeof entry);
        if (entry == 0) {
            continue;
        }
        if (out != NULL) {
            out[n].module = module;
            out[n].entry = entry;
            out[n].run = routine->run;
            out[n].name = routine->name;
            out[n].data = s;
            out[n].scratch = routine->scratch;
            out[n].flags = false;
            out[n].budget = 0;
            out[n].handler = routine->handler;
            out[n].run_only = false;
        }
        ++n;
    }
    return n;
}
