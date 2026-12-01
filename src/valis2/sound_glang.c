/*
 * The opening's sound driver: GLANG carries one of its own, of another
 * design than SND_XDRV's, and the routines its script engine calls it with.
 *
 * Its songs have the header of the game driver's (sound_driver.c): tempo at
 * $16, 9 tracks of 4 bytes at $1E (present when not 0, pan, offset of the
 * order list). Timer B is set to 256 - $1312D / (tempo x 16). The tracks
 * have a record of $30 bytes each, in this order: tracks 0 to 6 play FM
 * channels 7 down to 1, track 7 plays ADPCM samples (its "channel" is $FF),
 * track 8 is a percussion track on FM channel 0. An order list holds the
 * offsets of the patterns, $FFFF at its end; a track plays its list the
 * number of times the music asks (the loop count, $FF: for ever), then ends.
 * The patterns played by track 0 (channel 7) are counted, for the script's
 * MMACHI.
 *
 * The events of an FM or ADPCM track are 3 bytes: a note (octave in bits
 * 4-6, semitone in bits 0-3), its length and its gate (0: a rest; equal to
 * the length: tied to the next note of the same pitch); $E0 voice (ADPCM
 * track: the sample), $E1 volume, $E2 pan, $E4 detune (a byte more); $FD
 * ends the pattern. The percussion track's events are 2 bytes: an
 * instrument (from 1: a voice of its own table, which gives the note too;
 * 0: a rest) and its length. Instrument 3 plays on the output of bit 7 of
 * the channel's register $20 alone, 5 on that of bit 6, the others on both.
 *
 * An FM voice is 32 bytes: feedback and algorithm, the operators' DT1/MUL
 * (4), TL (4), KS/AR, D1R, DT2/D2R, D1L/RR (16), the LFO's wave, frequency
 * and depth and a byte (when the track sets the LFO), the sensitivities, a
 * byte kept, and for the percussion voices the note. The total levels of
 * the carriers come from the table of levels: the voice's level (row) and
 * the track's volume (column), 5 more on the tracks other than percussion,
 * plus the fade. The ADPCM samples are those of two banks (the track's,
 * and the script's effects: MKOUKA), $14 bytes per sample after $20 bytes:
 * its rate in the third byte, its offset in the bank and its size.
 *
 * The routines reach the chips in supervisor mode, entered and left by
 * _B_SUPER with the status register and stacks kept in memory.
 */
#include "valis2/delays.h"
#include "valis2/script.h"
#include "valis2/sound.h"

/* The driver's variables and tables (GLANG is not relocatable). */
enum {
    G_OPM_CONTROL = 0x04E9AC,    /* byte: OPM register $1B as last set (CT1, LFO wave) */
    G_ADPCM_BUSY = 0x04E9AE,     /* byte: $22 while a sample plays */
    G_ADPCM_ERROR = 0x04E9AF,    /* byte: the DMA error */
    G_ADPCM_PRIORITY = 0x04E9B0, /* word: 1 for the ADPCM track, the script's for an effect */
    G_SAVED_DMA_END = 0x04E9B2,  /* long */
    G_SAVED_DMA_ERROR = 0x04E9B6,
    G_TRACK_BANK = 0x04E9BA, /* long: the samples of the ADPCM track */
    G_SONG = 0x04E9BE,       /* long: the song */
    G_LOOPS = 0x04E9C2,      /* byte: times the tracks play their lists */
    G_ENDED = 0x04E9C3,      /* byte: tracks that ended */
    G_FADE_ON = 0x04E9C6,    /* byte: set: the music fades out (and keeps its volumes) */
    G_FADE_COUNT = 0x04E9C7, /* byte: ticks before the next step */
    G_FADE_LEVEL = 0x04E9C8, /* byte: attenuation, up to $7F */
    G_FADE_DONE = 0x04E9C9,  /* byte: $FF from an attenuation of $40 */
    G_PATTERNS = 0x04E9CA,   /* word: the patterns track 0 played */
    G_TEMPO = 0x04E9CC,      /* byte */
    G_CHANNEL = 0x04E9CD,    /* byte: the channel of the track at work ($FF: ADPCM) */
    G_FLAGS_KEPT = 0x04E9D1, /* byte */
    G_NOTE_CODES = 0x04E9D2, /* 12 bytes: the OPM's note code of each semitone */
    G_CARRIERS = 0x04E9DE,   /* 8 bytes: the carriers of each algorithm (bit 0: operator 1) */
    G_LEVELS = 0x04E9E6,     /* total levels: rows of 16 volumes */
    G_MUSIC_VOICES = 0x04EA66,
    G_PERCUSSION_VOICES = 0x04EE06,
    G_EFFECT_ENTRY = 0x04E8A0,  /* DMA chain entry of an effect: its data (long), size (word) */
    G_TRACK_ENTRY = 0x04EFA6,   /* that of a note of the ADPCM track */
    G_EFFECT_BANK = 0x08182C,   /* the effects (loaded by MKLOAD) */
    G_TRACKS = 0x0B583E,        /* 9 records of $30 bytes */
    G_SUPER_SR = 0x0B582C,      /* word: SR in supervisor mode */
    G_SUPER_SSP = 0x0B582E,     /* long: the system stack pointer _B_SUPER returned */
    G_SUPER_D0 = 0x0B5832,      /* long: D0 kept around _B_SUPER */
    G_SUPER_A1 = 0x0B5836,      /* long */
    G_SUPER_SP = 0x0B583A,      /* long */
    G_HANDLER_TICK = 0x049976,  /* the tick handler */
    G_HANDLER_END = 0x04A288,   /* the DMA end handler */
    G_HANDLER_ERROR = 0x04A268, /* the DMA error handler */
    G_DELAYS = 0x04A164,        /* words: delay loops before a sample, by rate */
    G_SONG_LOAD = 0x0494E6,     /* loads the song (below: DOS calls) */
    G_TRACK_BANK_LOAD = 0x049428,
    G_EFFECT_BANK_LOAD = 0x049558
};

/* The files of the driver, read through the DOS. */
enum {
    G_SONG_NAMES = 0x04E8B4,   /* longs: the file of each music */
    G_BANK_NAMES = 0x04E964,   /* longs: the file of each bank of samples */
    G_FILE_HANDLE = 0x05E9C2,  /* word: the file being read */
    G_SONG_SIZE = 0x05E9C4,    /* 4 bytes read first: the song's size in bytes 2-3 (low first) */
    G_SONG_DATA = 0x05E9C8,
    G_TRACK_BANK_DATA = 0x062C2C, /* the track's samples: $3E0 bytes of header, then the data */
    G_DOS_SONG_OPEN = 0x049500,
    G_DOS_SONG_SIZE = 0x049520,
    G_DOS_SONG_READ = 0x049546,
    G_DOS_SONG_CLOSE = 0x049552
};

/* What the script engine's routines use. */
enum {
    G_SOUND_OFF = 0x04720E,         /* word: set: no sound at all */
    G_MUSIC_ON = 0x042CEE,          /* word: $FF once a music was started */
    G_MUSIC_PLAYING = 0x042CEC,     /* word: its number */
    G_MUSIC_NUMBER = 0x05E9BA,      /* word: the music asked for (MSTART) */
    G_TRACK_BANK_NUMBER = 0x05E9BC, /* word: the bank asked for (MKLOAD) */
    G_EFFECT_NUMBER = 0x05E9BE,     /* word: the effect asked for (MKOUKA) */
    G_EFFECT_PRIORITY = 0x05E9C0,   /* word */
    G_MUSIC_WAIT = 0x042D32         /* word: the pattern MMACHI waits for */
};

/* A track's record. */
enum {
    T_ORDER = 0x00,      /* long: its order list's next entry (bytes 0-2 clear: the track is off) */
    T_AT = 0x04,         /* long: where it reads (0: at its next pattern) */
    T_DURATION = 0x08,   /* byte: ticks left in its event */
    T_GATE = 0x09,       /* byte: ticks left before its key off */
    T_CHANNEL = 0x0A,    /* byte: the channel's register $20 (pan, feedback, algorithm) */
    T_VOLUME = 0x0B,     /* byte: 0-$F */
    T_LEVELS = 0x0C,     /* 4 bytes: the voice's total levels, operator 4 first */
    T_PERCUSSION = 0x11, /* byte: $FF for the percussion track */
    T_SETS_LFO = 0x13,   /* byte: 1: its voices set the LFO */
    T_SENSITIVITY = 0x14, /* byte: the voice's PMS/AMS (kept, the register cleared) */
    T_TIE = 0x15,         /* byte: bit 7: tied to the next note */
    T_LFO_DELAY = 0x16,   /* byte */
    T_LFO_COUNT = 0x17,   /* byte */
    T_NOTE = 0x18,        /* byte */
    T_LOOPS = 0x19,       /* byte: times left to play its list ($FF: for ever) */
    T_LOOP = 0x1A,        /* long: where its list starts again */
    T_DETUNE = 0x1E,      /* word */
    T_NOTE_DETUNE = 0x20, /* word: the detune at the note's start */
    T_VOICE_BYTE = 0x22,  /* byte: the voice's last byte but one */
    T_NOTE_BYTE = 0x23,   /* byte: that byte at the note's start (cleared when out of range) */
    T_SAMPLE = 0x24,      /* byte: the ADPCM track's sample */
    T_25 = 0x25,
    TRACK_SIZE = 0x30,
    TRACK_COUNT = 9
};

enum {
    OPM_KEY_ON = 0x08,
    OPM_NOISE = 0x0F,
    OPM_TIMER_B = 0x12,
    OPM_TIMERS = 0x14,
    OPM_LFO_FREQUENCY = 0x18,
    OPM_LFO_DEPTH = 0x19,
    OPM_CONTROL = 0x1B,
    OPM_CHANNEL = 0x20,
    OPM_KEY_CODE = 0x28,
    OPM_KEY_FRACTION = 0x30,
    OPM_SENSITIVITY = 0x38,
    OPM_DETUNE_MULTIPLY = 0x40,
    OPM_TOTAL_LEVEL = 0x60,
    OPM_ATTACK = 0x80,
    OPM_OPERATOR = 8,
    TIMERS_RUN = 0x3E,
    ADPCM_TRACK = 0xFF /* the "channel" of the ADPCM track */
};

enum { EVENT_VOICE = 0xE0, EVENT_VOLUME = 0xE1, EVENT_PAN = 0xE2, EVENT_DETUNE = 0xE4 };
enum { END_OF_PATTERN = 0xFD, END_OF_ORDER = 0xFFFF };
enum {
    VECTOR_DMA_END = 0x1A8,
    VECTOR_DMA_ERROR = 0x1AC,
    IOCS_OPMINTST = 0x6A,
    IOCS_B_SUPER = 0x81
};
enum { SR_MASK_ALL = 0x0700, OCTAVE = 0x180 /* 12 semitones of 32 */ };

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

static uint8_t decrement8(v2r_ctx *r, uint32_t at)
{
    const uint8_t value = (uint8_t)(rd8(r, at) - 1u);

    wr8(r, at, value);
    return value;
}

/* The registers a routine keeps on the stack (MOVEM), put back. */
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

enum { ALL_REGISTERS = 0x7FFF };

static void raise_mask(v2r_ctx *r)
{
    v2r_set_sr(r, (uint16_t)(v2r_sr(r) | SR_MASK_ALL));
}

/* ---------------------------------------------------------------------------------------------
 * Supervisor mode, the chips
 */

/*
 * The routines that switch to supervisor mode keep D0, A1 and the stack
 * pointer in memory around _B_SUPER. The stack pointer they keep is the
 * game's at that depth: the rewrites, which push nothing, pass it along
 * ("stack": where the return address of the routine is, in the game).
 */

/*
 * Routine: supervisor mode (IOCS _B_SUPER), the system stack pointer it
 * returns and the status register then kept. D0 and A1 kept (through
 * memory), the stack pointer too (the system's returns it as it was).
 */
static void enter_supervisor(v2r_ctx *r, uint32_t stack)
{
    const uint32_t d0 = v2r_d(r, 0);
    const uint32_t a1 = v2r_a(r, 1);
    uint32_t ssp;

    wr32(r, G_SUPER_D0, d0);
    wr32(r, G_SUPER_A1, a1);
    wr32(r, G_SUPER_SP, stack);
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, 0xFFFFFF00u | IOCS_B_SUPER);
    ssp = v2r_d(r, 0);
    wr32(r, G_SUPER_SSP, ssp);
    /* SR as MOVE from SR reads it after MOVE.L D0: N and Z from D0, V and C clear. */
    wr16(r, G_SUPER_SR,
         (uint16_t)((v2r_sr(r) & 0xFFF0u) | (ssp == 0 ? V2R_Z : 0u) |
                    ((ssp & 0x80000000u) != 0 ? V2R_N : 0u)));
    v2r_set_a(r, 1, a1);
    v2r_set_d(r, 0, d0);
}

/* Routine: back from supervisor mode, with the status register and system stack kept. */
static void leave_supervisor(v2r_ctx *r, uint32_t stack)
{
    const uint32_t d0 = v2r_d(r, 0);
    const uint32_t a1 = v2r_a(r, 1);

    wr32(r, G_SUPER_D0, d0);
    wr32(r, G_SUPER_A1, a1);
    wr32(r, G_SUPER_SP, stack);
    v2r_set_sr(r, rd16(r, G_SUPER_SR));
    v2r_set_a(r, 1, rd32(r, G_SUPER_SSP));
    v2r_iocs(r, 0xFFFFFF00u | IOCS_B_SUPER);
    v2r_set_a(r, 1, a1);
    v2r_set_d(r, 0, d0);
}

static void enter_supervisor_routine(v2r_ctx *r)
{
    enter_supervisor(r, v2r_a(r, 7));
}

static void leave_supervisor_routine(v2r_ctx *r)
{
    leave_supervisor(r, v2r_a(r, 7));
}

/*
 * Pushes of the game between a routine's entry and the entry of one it
 * calls: the return address (BSR, JSR), after the registers it keeps
 * (MOVEM.L D0-D7/A0-A6).
 */
enum { CALL = 4, ALL_KEPT = 60 + 4 };

/* An OPM register written (the routine's D1.b register, D0.b value; no register changed). */
static void opm_write(v2r_ctx *r, uint8_t reg, uint8_t value)
{
    wr8(r, OPM_ADDRESS, reg);
    wr8(r, OPM_DATA, value);
}

static void opm_write_routine(v2r_ctx *r)
{
    opm_write(r, (uint8_t)v2r_d(r, 1), (uint8_t)v2r_d(r, 0));
}

/*
 * Register reg (D1.b: $1B, the control register) written with value's low
 * 6 bits (D0.b), its CT bits as kept.
 */
static void set_control(v2r_ctx *r, uint8_t reg, uint8_t value)
{
    const uint8_t control = (uint8_t)((rd8(r, G_OPM_CONTROL) & 0xC0u) | (value & 0x3Fu));

    wr8(r, G_OPM_CONTROL, control);
    opm_write(r, reg, control);
}

static void set_control_routine(v2r_ctx *r)
{
    set_control(r, (uint8_t)v2r_d(r, 1), (uint8_t)v2r_d(r, 0));
}

/* ---------------------------------------------------------------------------------------------
 * ADPCM
 */

/* Routine: the sample stopped, both outputs off (SR kept). */
static void adpcm_stop(v2r_ctx *r)
{
    const uint16_t sr = v2r_sr(r);

    wr16(r, G_ADPCM_BUSY, 0); /* with the error byte */
    wr16(r, G_ADPCM_PRIORITY, 0);
    wr8(r, PPI_CONTROL, 0x01);
    wr8(r, PPI_CONTROL, 0x03);
    wr8(r, ADPCM_COMMAND, 0x01);
    raise_mask(r);
    wr8(r, DMAC3_CCR, 0x10);
    v2r_set_sr(r, sr);
}

/* Routine: the sample stopped, unless an effect plays (priority above 1). */
static void adpcm_stop_unless_effect(v2r_ctx *r)
{
    if ((rd8(r, G_ADPCM_BUSY) & 0x7Fu) == 0 || rd16(r, G_ADPCM_PRIORITY) <= 1) {
        adpcm_stop(r);
    }
}

/*
 * A sample started (the routine at $04A170, not compared on its own: it
 * starts by waiting for the sample playing to end). A1, the chain entry;
 * D2.w, its size; D1.w, its rate (high byte, 2 and more: the 4 MHz clock)
 * and pan (bits 0-1). First, a byte copied from (A6) to (A0), both moved
 * on (a slip of the driver: A6 is whatever its caller had), and a delay.
 * Left behind: A0, A6 moved on; D0 = $FFFF then its low byte the PPI's port
 * C; D1.w bit 15 cleared.
 */
static void adpcm_start(v2r_ctx *r)
{
    uint16_t request = (uint16_t)v2r_d(r, 1);
    uint16_t rate;
    uint8_t control;
    uint8_t pan;
    uint8_t port;

    while (rd8(r, G_ADPCM_BUSY) != 0) {
        v2r_wait_for_interrupt(r);
    }
    if ((int16_t)request >= 0) {
        const uint32_t from = v2r_a(r, 6);
        const uint32_t to = v2r_a(r, 0);
        /* The delay by rate: so many times `moveq #$34,d0; dbra d0,*`. */
        const uint16_t turns = rd16(r, G_DELAYS + ((request >> 7) & 0xEu));

        wr8(r, to, rd8(r, from));
        v2r_set_a(r, 6, from + 1);
        v2r_set_a(r, 0, to + 1);
        v2r_delay(r, (uint64_t)(turns + 1u) * (T_MOVEQ + delay_dbra(0x34)) + delay_dbra(turns));
        v2r_set_d(r, 0, 0xFFFF);
    }
    request &= 0x7FFFu;
    wr8(r, G_ADPCM_BUSY, 0x22);
    wr8(r, DMAC3_OCR, 0x3E);
    wr8(r, DMAC3_CSR, 0xFF);
    wr32(r, DMAC3_BAR, v2r_a(r, 1));
    wr16(r, DMAC3_BTC, (uint16_t)v2r_d(r, 2));
    control = (uint8_t)(rd8(r, G_OPM_CONTROL) | 0x80u);
    rate = request;
    if (rate >= 0x200) {
        rate = (uint16_t)(rate - 0x200);
        control &= 0x7Fu;
    }
    wr8(r, G_OPM_CONTROL, control);
    opm_write(r, OPM_CONTROL, control);
    pan = (uint8_t)(rate & 3u);
    if (pan == 0 || pan == 3) {
        pan ^= 3u;
    }
    port = (uint8_t)((rd8(r, PPI_PORT_C) & 0xF0u) | (uint8_t)(((rate >> 8) << 2) | pan));
    wr8(r, DMAC3_CCR, 0x88);
    wr8(r, PPI_PORT_C, port);
    wr8(r, ADPCM_COMMAND, 0x02);
    v2r_set_d(r, 0, (v2r_d(r, 0) & 0xFFFF0000u) | (rate & 0xFF00u) | port);
    v2r_set_d16(r, 1, request);
}

/* Handlers: the end of a transfer, or its error. Outputs off unless bit 7 of the state was set. */
static void adpcm_done(v2r_ctx *r, bool error)
{
    const uint8_t state = rd8(r, G_ADPCM_BUSY);

    if (error) {
        wr8(r, G_ADPCM_BUSY, 0);
        wr16(r, G_ADPCM_PRIORITY, 0);
        wr8(r, G_ADPCM_ERROR, rd8(r, DMAC3_CER));
    } else {
        wr16(r, G_ADPCM_BUSY, 0);
        wr16(r, G_ADPCM_PRIORITY, 0);
    }
    if ((state & 0x80u) == 0) {
        wr8(r, PPI_CONTROL, 0x01);
        wr8(r, PPI_CONTROL, 0x03);
        wr8(r, ADPCM_COMMAND, 0x01);
    }
    (void)rd8(r, DMAC3_CSR);
    wr8(r, DMAC3_CSR, 0xFF);
}

static void adpcm_end(v2r_ctx *r)
{
    adpcm_done(r, false);
}

static void adpcm_error(v2r_ctx *r)
{
    adpcm_done(r, true);
}

/* A sample of a bank (its entries $14 bytes each, after $20) as a chain entry: A1, D2, D1. */
static void sample_entry(v2r_ctx *r, uint32_t bank, unsigned number, uint32_t entry,
                         uint8_t pan_byte, bool pan_from_track)
{
    const uint32_t sample = bank + 0x20 + 0x14 * number;
    const uint32_t size = rd32(r, sample + 8);
    uint16_t request = (uint16_t)(rd8(r, sample + 2) << 8);

    request |= pan_from_track ? (uint8_t)(((pan_byte << 2) | (pan_byte >> 6)) & 3u) : pan_byte;
    v2r_set_a(r, 0, sample);
    v2r_set_a(r, 1, bank + rd32(r, sample + 4));
    v2r_set_d(r, 2, size);
    v2r_set_d16(r, 1, request);
    wr32(r, entry, v2r_a(r, 1));
    wr16(r, entry + 4, (uint16_t)size);
    v2r_set_a(r, 1, entry);
}

/* Routine: the script's effect (MKOUKA) played, unless an effect of higher priority plays. */
static void effect_play(v2r_ctx *r)
{
    const registers kept = keep(r);

    if ((rd8(r, G_ADPCM_BUSY) & 0x7Fu) == 0 ||
        rd16(r, G_ADPCM_PRIORITY) <= rd16(r, G_EFFECT_PRIORITY)) {
        adpcm_stop(r);
        v2r_set_d(r, 0, 0x14u * rd16(r, G_EFFECT_NUMBER));
        sample_entry(r, G_EFFECT_BANK, rd16(r, G_EFFECT_NUMBER), G_EFFECT_ENTRY, 3, false);
        wr16(r, G_ADPCM_PRIORITY, rd16(r, G_EFFECT_PRIORITY));
        adpcm_start(r);
    }
    put_back(r, &kept, ALL_REGISTERS);
}

/* ---------------------------------------------------------------------------------------------
 * FM voices and notes
 */

/* Routine: D4 = the carriers of the algorithm of the track at A3 (bit 0: operator 1). */
static unsigned carriers(v2r_ctx *r, uint32_t track)
{
    return rd8(r, G_CARRIERS + (rd8(r, track + T_CHANNEL) & 7u));
}

static void carriers_routine(v2r_ctx *r)
{
    v2r_set_d(r, 4, carriers(r, v2r_a(r, 3)));
}

/*
 * Routine: the total level of a carrier, from the table of levels: the
 * voice's level D4.b (its row), the track's volume D3.b (its column); 5
 * more on a track other than percussion. In D0.b.
 */
static uint8_t level_of(v2r_ctx *r, uint32_t track, uint8_t level, uint8_t volume)
{
    const unsigned index = (uint8_t)(0x0Fu - volume) + (level & 0x70u);
    uint8_t value = rd8(r, G_LEVELS + index);

    if (rd8(r, track + T_PERCUSSION) == 0) {
        value = (uint8_t)(value + 5u);
    }
    return value;
}

static void level_routine(v2r_ctx *r)
{
    v2r_set_d8(r, 0, level_of(r, v2r_a(r, 3), (uint8_t)v2r_d(r, 4), (uint8_t)v2r_d(r, 3)));
}

/* A carrier's level plus the fade, at most $7F. */
static uint8_t faded(v2r_ctx *r, uint8_t level)
{
    const uint8_t value = (uint8_t)(level + rd8(r, G_FADE_LEVEL));

    return (int8_t)value < 0 ? 0x7F : value;
}

/*
 * Routine: voice D2.b of the table at A2 set on the channel at work, for the
 * track at A3: its registers written, its levels kept (the carriers' with
 * the volume and fade), its LFO when the track sets it.
 * Left behind: A2 on the voice's last byte, D2.b the percussion's note (or
 * 0 on another track) and bits 8-15 those of the voice's offset, D0 = 0,
 * D1.b and D7.b = the channel's sensitivity register, D3 = D4 = 0.
 */
static void set_voice(v2r_ctx *r)
{
    const uint32_t track = v2r_a(r, 3);
    const uint16_t offset = (uint16_t)((v2r_d(r, 2) & 0xFFu) << 5);
    const uint32_t voice = v2r_a(r, 2) + offset;
    const uint8_t channel = rd8(r, G_CHANNEL);
    const uint8_t control =
        (uint8_t)((rd8(r, voice) & 0x3Fu) | (rd8(r, track + T_CHANNEL) & 0xC0u));
    unsigned mask;
    uint8_t last;

    wr8(r, track + T_CHANNEL, control);
    opm_write(r, (uint8_t)(OPM_CHANNEL + channel), control);
    for (unsigned op = 0; op < 4; ++op) {
        opm_write(r, (uint8_t)(OPM_DETUNE_MULTIPLY + channel + OPM_OPERATOR * op),
                  rd8(r, voice + 1 + op));
    }
    mask = carriers(r, track);
    for (unsigned op = 0; op < 4; ++op) {
        const uint8_t level = rd8(r, voice + 5 + op);
        uint8_t value = level;

        wr8(r, track + T_LEVELS + 3 - op, level);
        if (mask & (1u << op)) {
            value = faded(r, level_of(r, track, level, rd8(r, track + T_VOLUME)));
        }
        opm_write(r, (uint8_t)(OPM_TOTAL_LEVEL + channel + OPM_OPERATOR * op), value);
    }
    for (unsigned i = 0; i < 16; ++i) {
        opm_write(r, (uint8_t)(OPM_ATTACK + channel + OPM_OPERATOR * i), rd8(r, voice + 9 + i));
    }
    if (rd8(r, track + T_SETS_LFO) == 1) {
        set_control(r, OPM_CONTROL, rd8(r, voice + 25));
        opm_write(r, OPM_LFO_FREQUENCY, rd8(r, voice + 26));
        opm_write(r, OPM_LFO_DEPTH, rd8(r, voice + 27));
        wr8(r, track + T_LFO_DELAY, 0x14); /* (the voice's byte read, then replaced) */
    }
    wr8(r, track + T_SENSITIVITY, rd8(r, voice + 29));
    opm_write(r, (uint8_t)(OPM_SENSITIVITY + channel), 0);
    wr8(r, track + T_VOICE_BYTE, rd8(r, voice + 30));
    last = rd8(r, track + T_PERCUSSION);
    if (last != 0) {
        last = rd8(r, voice + 31);
    }
    v2r_set_a(r, 2, voice + 31);
    v2r_set_d(r, 2, (offset & 0xFF00u) | last);
    v2r_set_d(r, 0, 0);
    v2r_set_d8(r, 1, (uint8_t)(OPM_SENSITIVITY + channel));
    v2r_set_d8(r, 7, (uint8_t)(OPM_SENSITIVITY + channel));
    v2r_set_d(r, 3, 0);
    v2r_set_d(r, 4, 0);
}

/*
 * Routine: the carriers' total levels of the track at A3 from its volume
 * (no fade), the other operators' as kept.
 * Left behind: D0.b the last level, D1.b the register after them, D3 = $FFFF, D4 = 0.
 */
static void volume_out(v2r_ctx *r)
{
    const uint32_t track = v2r_a(r, 3);
    const uint8_t channel = rd8(r, G_CHANNEL);
    const unsigned mask = carriers(r, track);
    uint8_t value = 0;

    for (unsigned op = 0; op < 4; ++op) {
        value = rd8(r, track + T_LEVELS + 3 - op);
        if (mask & (1u << op)) {
            value = level_of(r, track, value, rd8(r, track + T_VOLUME));
        }
        opm_write(r, (uint8_t)(OPM_TOTAL_LEVEL + channel + OPM_OPERATOR * op), value);
    }
    v2r_set_d8(r, 0, value);
    v2r_set_d8(r, 1, (uint8_t)(OPM_TOTAL_LEVEL + channel + 4 * OPM_OPERATOR));
    v2r_set_d(r, 3, 0xFFFF);
    v2r_set_d(r, 4, 0);
}

/*
 * Routine: the pitch of note D2.b (with the track's detune) on the channel
 * at work: key code and fraction, in 32nds of a semitone. A pitch out of
 * range is taken back by the detune, and clears the note's byte.
 */
static void pitch_out(v2r_ctx *r)
{
    const uint32_t track = v2r_a(r, 3);
    const uint8_t note = (uint8_t)v2r_d(r, 2);
    const uint16_t detune = rd16(r, track + T_DETUNE);
    const uint8_t channel = rd8(r, G_CHANNEL);
    const uint32_t sum = (uint32_t)((note & 0x0Fu) * 32u + ((note >> 4) & 7u) * OCTAVE) + detune;
    const unsigned carry = sum > 0xFFFF ? 1u : 0u;
    const uint32_t difference = (sum & 0xFFFFu) - 0x60u - carry;
    const unsigned borrow = difference > 0xFFFF ? 1u : 0u;
    uint16_t pitch = (uint16_t)difference;
    unsigned rest;

    if (pitch >= (borrow != 0 ? 0xC01u : 0xC00u)) {
        pitch = (uint16_t)(pitch - detune - borrow);
        wr8(r, track + T_NOTE_BYTE, 0);
    }
    rest = pitch % OCTAVE;
    opm_write(r, (uint8_t)(OPM_KEY_CODE + channel),
              (uint8_t)((pitch / OCTAVE) << 4 | rd8(r, G_NOTE_CODES + ((rest >> 5) & 0x0Fu))));
    opm_write(r, (uint8_t)(OPM_KEY_FRACTION + channel), (uint8_t)((rest & 0x1Fu) << 3));
}

/*
 * Routine: the note of the track at A3 started: its detune and byte kept;
 * the channel keyed on, or (ADPCM track) its sample played, unless an
 * effect plays. Left behind (FM): D0.b the key on, D1 = 8; (ADPCM) A6 moved on.
 */
static void note_on(v2r_ctx *r)
{
    const uint32_t track = v2r_a(r, 3);
    const uint8_t channel = rd8(r, G_CHANNEL);

    wr8(r, track + T_NOTE_BYTE, rd8(r, track + T_VOICE_BYTE));
    wr16(r, track + T_NOTE_DETUNE, rd16(r, track + T_DETUNE));
    v2r_set_d8(r, 0, channel);
    if ((int8_t)channel >= 0) {
        v2r_set_d(r, 1, OPM_KEY_ON);
        v2r_set_d8(r, 0, (uint8_t)(channel | 0x78u));
        opm_write(r, OPM_KEY_ON, (uint8_t)(channel | 0x78u));
        return;
    }
    {
        const registers kept = keep(r);

        if ((rd8(r, G_ADPCM_BUSY) & 0x7Fu) == 0 || rd16(r, G_ADPCM_PRIORITY) <= 1) {
            adpcm_stop(r);
            sample_entry(r, rd32(r, G_TRACK_BANK), rd8(r, track + T_SAMPLE), G_TRACK_ENTRY,
                         rd8(r, track + T_CHANNEL), true);
            wr16(r, G_ADPCM_PRIORITY, 1);
            adpcm_start(r);
        }
        put_back(r, &kept, V2R_D0 | V2R_D1 | V2R_D2 | V2R_A0 | V2R_A1);
    }
}

/* Routine: the channel at work keyed off (the ADPCM track: its sample stopped, unless...). */
static void key_off(v2r_ctx *r)
{
    const uint8_t channel = rd8(r, G_CHANNEL);

    v2r_set_d8(r, 0, channel);
    if ((int8_t)channel < 0) {
        adpcm_stop_unless_effect(r);
        return;
    }
    v2r_set_d8(r, 0, channel & 7u);
    v2r_set_d(r, 1, OPM_KEY_ON);
    opm_write(r, OPM_KEY_ON, channel & 7u);
}

/* Routine: key off at the end of the gate, unless the note is tied. */
static void gate_end(v2r_ctx *r)
{
    if ((int8_t)rd8(r, v2r_a(r, 3) + T_TIE) >= 0) {
        key_off(r);
    }
}

/* Routine: the note tied. */
static void tie(v2r_ctx *r)
{
    wr8(r, v2r_a(r, 3) + T_TIE, 0x80);
}

static void nothing(v2r_ctx *r)
{
    (void)r;
}

/* ---------------------------------------------------------------------------------------------
 * Tracks
 */

/*
 * Routine: the next pattern of the track at A3, from its order list: A0
 * and its reading there (D0, the pattern's offset). At the end of its list
 * the track plays it again (its loop count down) or ends (switched off).
 */
static void next_pattern(v2r_ctx *r)
{
    const uint32_t track = v2r_a(r, 3);
    uint32_t at = rd32(r, track + T_ORDER);

    for (;;) {
        const uint16_t offset = (uint16_t)(rd8(r, at + 1) << 8 | rd8(r, at));
        uint32_t pattern;

        at += 2;
        wr32(r, track + T_ORDER, at);
        v2r_set_d(r, 0, offset);
        v2r_set_a(r, 0, at);
        if (offset != END_OF_ORDER) {
            if (rd8(r, G_CHANNEL) == 7) {
                wr16(r, G_PATTERNS, (uint16_t)(rd16(r, G_PATTERNS) + 1u));
            }
            pattern = rd32(r, G_SONG) + offset;
            wr32(r, track + T_AT, pattern);
            v2r_set_a(r, 0, pattern);
            v2r_set_a(r, 2, pattern);
            return;
        }
        if (rd8(r, track + T_LOOPS) == 0) {
            wr16(r, track + T_ORDER, 0);
            wr8(r, track + T_ORDER + 2, 0);
            wr8(r, G_ENDED, (uint8_t)(rd8(r, G_ENDED) + 1u));
            return;
        }
        if (rd8(r, track + T_LOOPS) != 0xFF) {
            wr8(r, track + T_LOOPS, (uint8_t)(rd8(r, track + T_LOOPS) - 1u));
        }
        at = rd32(r, track + T_LOOP);
        if (rd8(r, G_CHANNEL) == 7) {
            wr16(r, G_PATTERNS, 1);
        }
    }
}

static bool track_on(v2r_ctx *r, uint32_t track)
{
    return (rd32(r, track + T_ORDER) & 0xFFFFFF00u) != 0;
}

/* A note of the percussion track: its instrument's voice and note, pan, key on. */
static void percussion_note(v2r_ctx *r, uint32_t track, uint8_t instrument)
{
    const registers kept = keep(r);
    uint8_t pan;
    uint8_t control;

    v2r_set_a(r, 2, G_PERCUSSION_VOICES);
    v2r_set_d8(r, 2, (uint8_t)(instrument - 1u));
    set_voice(r);
    wr8(r, track + T_NOTE, (uint8_t)v2r_d(r, 2));
    pitch_out(r);
    pan = instrument == 3 ? 0x80 : instrument == 5 ? 0x40 : 0xC0;
    control = (uint8_t)((rd8(r, track + T_CHANNEL) & 0x3Fu) | pan);
    wr8(r, track + T_CHANNEL, control);
    opm_write(r, (uint8_t)(OPM_CHANNEL + rd8(r, G_CHANNEL)), control);
    note_on(r);
    put_back(r, &kept, V2R_D3 | V2R_D4 | V2R_A0);
}

/*
 * The events of the track at A3 up to one that lasts (or the track off),
 * read from A0 (its pattern). Returns where the next tick reads.
 */
static void track_events(v2r_ctx *r, uint32_t track)
{
    const uint8_t channel = rd8(r, G_CHANNEL);

    for (;;) {
        uint32_t at = rd32(r, track + T_AT);
        uint8_t event;
        uint8_t length;
        uint8_t value;

        if (at == 0) {
            next_pattern(r);
            at = v2r_a(r, 0);
        }
        if (!track_on(r, track)) {
            return;
        }
        if (rd8(r, track + T_PERCUSSION) != 0) {
            event = rd8(r, at++);
            if (event == END_OF_PATTERN) {
                next_pattern(r);
                continue;
            }
            length = rd8(r, at++);
            wr32(r, track + T_AT, at);
            wr8(r, track + T_DURATION, length);
            wr8(r, track + T_GATE, length);
            if (event == 0) {
                wr8(r, track + T_TIE, 1);
                key_off(r);
            } else {
                percussion_note(r, track, event);
            }
            if (length != 0) {
                return;
            }
            continue;
        }
        event = rd8(r, at++);
        length = rd8(r, at++);
        wr8(r, track + T_DURATION, length);
        value = rd8(r, at++);
        wr32(r, track + T_AT, at);
        switch (event) {
        case END_OF_PATTERN:
            next_pattern(r);
            continue;
        case EVENT_VOICE:
            if (channel == ADPCM_TRACK) {
                wr8(r, track + T_SAMPLE, value);
            } else {
                const registers kept = keep(r);

                v2r_set_a(r, 2, G_MUSIC_VOICES);
                v2r_set_d8(r, 2, value);
                set_voice(r);
                put_back(r, &kept, V2R_D3 | V2R_D4 | V2R_A0);
            }
            break;
        case EVENT_VOLUME:
            if (channel != ADPCM_TRACK && rd8(r, G_FADE_ON) == 0) {
                const registers kept = keep(r);

                wr8(r, track + T_VOLUME, value >> 3);
                volume_out(r);
                put_back(r, &kept, V2R_D3 | V2R_D4 | V2R_A0);
            }
            break;
        case EVENT_PAN: {
            const uint8_t control = (uint8_t)(((value >> 2 | value << 6) & 0xC0u) |
                                              (rd8(r, track + T_CHANNEL) & 0x3Fu));

            wr8(r, track + T_DURATION, length);
            wr8(r, track + T_CHANNEL, control);
            if (channel != ADPCM_TRACK) {
                opm_write(r, (uint8_t)(OPM_CHANNEL + channel), control);
            }
            break;
        }
        case EVENT_DETUNE:
            if (channel != ADPCM_TRACK) {
                const uint8_t high = rd8(r, at);

                wr32(r, track + T_AT, at + 1);
                wr8(r, track + T_DURATION, length);
                wr8(r, track + T_DETUNE, high);
                wr8(r, track + T_DETUNE + 1, value);
                v2r_set_d8(r, 2, rd8(r, track + T_NOTE));
                pitch_out(r);
            }
            break;
        default: {
            uint8_t flags;

            wr8(r, track + T_GATE, value);
            if (value == 0) {
                wr8(r, track + T_TIE, 1);
                key_off(r);
                break;
            }
            if (channel != ADPCM_TRACK) {
                const registers kept = keep(r);

                v2r_set_d8(r, 2, event);
                pitch_out(r);
                put_back(r, &kept, V2R_D2 | V2R_D3 | V2R_D4 | V2R_A0);
            }
            if (event != rd8(r, track + T_NOTE)) {
                wr8(r, track + T_TIE, rd8(r, track + T_TIE) & 0x7Fu);
            }
            wr8(r, track + T_NOTE, event);
            flags = rd8(r, track + T_TIE);
            wr8(r, G_FLAGS_KEPT, flags);
            wr8(r, track + T_TIE, 0);
            if (value == length) {
                tie(r);
            }
            wr8(r, track + T_GATE, (uint8_t)(value + 1u));
            if ((flags & 0x80u) == 0) {
                note_on(r);
                wr8(r, track + T_LFO_COUNT, rd8(r, track + T_LFO_DELAY));
            }
            break;
        }
        }
        if (rd8(r, track + T_DURATION) != 0) {
            return;
        }
    }
}

/* Routine: a tick of the track at A3 (its channel at work set). */
static void track_tick(v2r_ctx *r)
{
    const uint32_t track = v2r_a(r, 3);

    if (!track_on(r, track)) {
        return;
    }
    if (decrement8(r, track + T_LFO_COUNT) == 0) {
        nothing(r); /* (the end of the LFO's delay: nothing) */
    }
    if (decrement8(r, track + T_GATE) == 0) {
        gate_end(r);
    }
    if (decrement8(r, track + T_DURATION) == 0) {
        track_events(r, track);
    }
}

/* The channel of a track number (0-8) in the ticks: 7 down to 1, then $FF (ADPCM), then 0. */
static uint8_t tick_channel(unsigned number)
{
    const uint8_t counter = (uint8_t)(TRACK_COUNT - number); /* 9 down to 1 */

    if (counter == 2) {
        return ADPCM_TRACK;
    }
    return counter >= 2 ? (uint8_t)(counter - 2) : 0;
}

/*
 * Routine: a step of the fade, every 15 ticks: its attenuation up by one
 * (at most $7F, done from $40), the carriers of every track written again.
 * In the fade, tracks 7 and 8 both work on channel 0.
 */
static void fade_step(v2r_ctx *r)
{
    uint8_t level;

    if (rd8(r, G_FADE_ON) == 0 || decrement8(r, G_FADE_COUNT) != 0) {
        return;
    }
    wr8(r, G_FADE_COUNT, 0x0F);
    level = (uint8_t)(rd8(r, G_FADE_LEVEL) + 1u);
    if ((int8_t)level < 0) {
        level = (uint8_t)(level - 1u);
    }
    wr8(r, G_FADE_LEVEL, level);
    if (level == 0x40) {
        wr8(r, G_FADE_DONE, 0xFF);
    }
    for (unsigned number = 0; number < TRACK_COUNT; ++number) {
        const uint32_t track = G_TRACKS + TRACK_SIZE * number;
        const uint8_t counter = (uint8_t)(TRACK_COUNT - number);
        const uint8_t channel = counter >= 2 ? (uint8_t)(counter - 2) : 0;
        const unsigned mask = carriers(r, track);

        wr8(r, G_CHANNEL, channel);
        for (unsigned op = 0; op < 4; ++op) {
            if (mask & (1u << op)) {
                const uint8_t value =
                    level_of(r, track, rd8(r, track + T_LEVELS + 3 - op), rd8(r, track + T_VOLUME));

                opm_write(r, (uint8_t)(OPM_TOTAL_LEVEL + channel + OPM_OPERATOR * op),
                          faded(r, value));
            }
        }
    }
}

/* Handler: a tick of the music (OPM timer B): the fade, each track, the timer's flag reset. */
static void tick(v2r_ctx *r)
{
    const registers kept = keep(r);
    /* The tracks decoded and the OPM written register by register: much work between accesses. */
    const unsigned cost = v2r_access_cost(r, 39);

    fade_step(r);
    for (unsigned number = 0; number < TRACK_COUNT; ++number) {
        wr8(r, G_CHANNEL, tick_channel(number));
        v2r_set_a(r, 3, G_TRACKS + TRACK_SIZE * number);
        track_tick(r);
    }
    opm_write(r, OPM_TIMERS, TIMERS_RUN);
    put_back(r, &kept, ALL_REGISTERS);
    v2r_access_cost(r, cost);
}

/* ---------------------------------------------------------------------------------------------
 * Songs
 */

/* Routine: the 8 channels keyed off, noise off, the key fractions set, the ADPCM track's sample
 * stopped. */
static void silence(v2r_ctx *r)
{
    for (unsigned channel = 8; channel-- > 0;) {
        opm_write(r, OPM_KEY_ON, (uint8_t)channel);
    }
    opm_write(r, OPM_NOISE, 0);
    for (unsigned channel = 0; channel < 8; ++channel) {
        opm_write(r, (uint8_t)(OPM_KEY_FRACTION + channel), 0x14);
    }
    wr8(r, G_ENDED, 0);
    adpcm_stop_unless_effect(r);
}

/*
 * Routine: the tracks of the song made from its header, after a silence.
 * The percussion track (the last) gets its first voice.
 */
static void song_tracks(v2r_ctx *r)
{
    const uint32_t song = rd32(r, G_SONG);

    for (unsigned i = 0; i < TRACK_COUNT * TRACK_SIZE; i += 4) {
        wr32(r, G_TRACKS + i, 0);
    }
    wr8(r, G_FADE_DONE, 0);
    wr8(r, G_FADE_LEVEL, 0);
    wr16(r, G_PATTERNS, 0);
    wr8(r, G_FADE_COUNT, 1);
    silence(r);
    wr8(r, G_TEMPO, rd8(r, song + 0x16));
    for (unsigned number = 0; number < TRACK_COUNT; ++number) {
        const uint32_t entry = song + 0x1E + 4 * number;
        const uint32_t track = G_TRACKS + TRACK_SIZE * number;
        uint32_t order;

        if (rd8(r, entry) == 0) {
            continue;
        }
        wr8(r, track + T_CHANNEL, (uint8_t)(rd8(r, entry + 1) >> 2 | rd8(r, entry + 1) << 6));
        order = song + (uint32_t)(rd8(r, entry + 3) << 8 | rd8(r, entry + 2));
        wr32(r, track + T_ORDER, order);
        wr32(r, track + T_LOOP, order + 2);
        wr32(r, track + T_AT, 0);
        wr16(r, track + T_DETUNE, 0);
        wr8(r, track + T_PERCUSSION, 0);
        wr8(r, track + T_TIE, 0);
        wr8(r, track + T_SAMPLE, 0);
        wr8(r, track + T_25, 4);
        wr8(r, track + T_VOLUME, 0x0F);
        wr8(r, track + T_LOOPS, rd8(r, G_LOOPS));
        wr8(r, track + T_DURATION, 1);
        wr8(r, track + T_GATE, 2);
        wr8(r, track + T_SETS_LFO, 1);
        if (number == TRACK_COUNT - 1) {
            const registers kept = keep(r);

            wr8(r, G_CHANNEL, 0);
            wr8(r, track + T_PERCUSSION, 0xFF);
            v2r_set_a(r, 3, track);
            v2r_set_a(r, 2, G_PERCUSSION_VOICES);
            v2r_set_d8(r, 2, 0);
            set_voice(r);
            put_back(r, &kept, V2R_D3 | V2R_D4 | V2R_D5 | V2R_D6 | V2R_A0 | V2R_A2 | V2R_A3);
        }
    }
}

/*
 * Routine: the song started (in supervisor mode): its tracks, timer B from
 * its tempo, the timer on.
 */
static void song_start(v2r_ctx *r, uint32_t stack)
{
    const registers kept = keep(r);
    uint16_t sr;
    uint16_t divisor;

    enter_supervisor(r, stack - ALL_KEPT);
    sr = v2r_sr(r);
    raise_mask(r);
    wr8(r, G_FADE_ON, 0);
    wr8(r, G_PATTERNS, 0); /* the high byte of the counter */
    wr8(r, G_ENDED, 0);
    song_tracks(r);
    divisor = (uint16_t)(rd8(r, G_TEMPO) << 4);
    if (divisor != 0) {
        opm_write(r, OPM_TIMER_B, (uint8_t)(0u - (uint8_t)(0x1312Du / divisor)));
    }
    v2r_set_sr(r, sr);
    v2r_set_d(r, 1, OPM_TIMERS);
    v2r_set_d(r, 0, TIMERS_RUN);
    opm_write(r, OPM_TIMERS, TIMERS_RUN);
    leave_supervisor(r, stack - ALL_KEPT);
    put_back(r, &kept, ALL_REGISTERS);
}

/* Routine: the song stopped: timers off, every track off, silence. */
static void song_stop(v2r_ctx *r, uint32_t stack)
{
    enter_supervisor(r, stack - CALL);
    v2r_set_d(r, 1, OPM_TIMERS);
    v2r_set_d(r, 0, 0);
    opm_write(r, OPM_TIMERS, 0);
    leave_supervisor(r, stack - CALL);
    for (unsigned number = 0; number < TRACK_COUNT; ++number) {
        wr16(r, G_TRACKS + TRACK_SIZE * number + T_ORDER, 0);
        wr8(r, G_TRACKS + TRACK_SIZE * number + T_ORDER + 2, 0);
    }
    v2r_set_d(r, 3, 0xFFFF);
    v2r_set_a(r, 3, G_TRACKS + TRACK_COUNT * TRACK_SIZE);
    enter_supervisor(r, stack - CALL);
    silence(r);
    leave_supervisor(r, stack - CALL);
}

/* Routine: the handlers installed (DMA, OPM by IOCS _OPMINTST), the timers stopped. */
static void install(v2r_ctx *r, uint32_t stack)
{
    const registers kept = keep(r);
    uint16_t sr;

    enter_supervisor(r, stack - ALL_KEPT);
    sr = v2r_sr(r);
    raise_mask(r);
    wr32(r, G_SAVED_DMA_END, rd32(r, VECTOR_DMA_END));
    wr32(r, G_SAVED_DMA_ERROR, rd32(r, VECTOR_DMA_ERROR));
    wr32(r, VECTOR_DMA_END, G_HANDLER_END);
    wr32(r, VECTOR_DMA_ERROR, G_HANDLER_ERROR);
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, IOCS_OPMINTST);
    v2r_set_a(r, 1, G_HANDLER_TICK);
    v2r_iocs(r, IOCS_OPMINTST);
    v2r_set_sr(r, sr);
    v2r_set_d(r, 1, OPM_TIMERS);
    v2r_set_d(r, 0, 0);
    opm_write(r, OPM_TIMERS, 0);
    leave_supervisor(r, stack - ALL_KEPT);
    put_back(r, &kept, ALL_REGISTERS);
}

/* Routine: the handlers removed, the timers stopped. */
static void remove_handlers(v2r_ctx *r, uint32_t stack)
{
    const registers kept = keep(r);
    uint16_t sr;

    enter_supervisor(r, stack - ALL_KEPT);
    v2r_set_d(r, 1, OPM_TIMERS);
    v2r_set_d(r, 0, 0);
    opm_write(r, OPM_TIMERS, 0);
    sr = v2r_sr(r);
    raise_mask(r);
    wr32(r, VECTOR_DMA_END, rd32(r, G_SAVED_DMA_END));
    wr32(r, VECTOR_DMA_ERROR, rd32(r, G_SAVED_DMA_ERROR));
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, IOCS_OPMINTST);
    v2r_set_sr(r, sr);
    leave_supervisor(r, stack - ALL_KEPT);
    put_back(r, &kept, ALL_REGISTERS);
}

/* Routine: the driver started: handlers installed, the OPM's CT bits cleared. */
static void start_driver(v2r_ctx *r, uint32_t stack)
{
    const registers kept = keep(r);

    install(r, stack - ALL_KEPT);
    enter_supervisor(r, stack - ALL_KEPT);
    wr8(r, G_OPM_CONTROL, 0);
    leave_supervisor(r, stack - ALL_KEPT);
    put_back(r, &kept, ALL_REGISTERS);
}

/* The routines the script engine's calls jump to (all registers kept). */
static void driver_start_call(v2r_ctx *r, uint32_t stack)
{
    const registers kept = keep(r);

    start_driver(r, stack - ALL_KEPT);
    put_back(r, &kept, ALL_REGISTERS);
}

static void music_start_call(v2r_ctx *r, uint32_t stack)
{
    const registers kept = keep(r);

    song_stop(r, stack - ALL_KEPT);
    v2r_call(r, G_SONG_LOAD); /* the song read from the disk */
    song_start(r, stack - ALL_KEPT);
    put_back(r, &kept, ALL_REGISTERS);
}

static void music_stop_call(v2r_ctx *r, uint32_t stack)
{
    const registers kept = keep(r);

    song_stop(r, stack - ALL_KEPT);
    put_back(r, &kept, ALL_REGISTERS);
}

static void driver_stop_call(v2r_ctx *r, uint32_t stack)
{
    const registers kept = keep(r);

    remove_handlers(r, stack - ALL_KEPT);
    put_back(r, &kept, ALL_REGISTERS);
}

/* ---------------------------------------------------------------------------------------------
 * The script engine's routines (GLANG)
 */

static bool sound_off(v2r_ctx *r)
{
    return rd16(r, G_SOUND_OFF) != 0;
}

/* MSTART: the music asked for started, unless it plays already. */
void sound_glang_music_start(v2r_ctx *r, uint32_t stack)
{
    if (sound_off(r)) {
        return;
    }
    v2r_set_d16(r, 0, rd16(r, G_MUSIC_PLAYING));
    if (rd16(r, G_MUSIC_ON) != 0 && rd16(r, G_MUSIC_PLAYING) == rd16(r, G_MUSIC_NUMBER)) {
        return;
    }
    v2r_set_a(r, 0, 0x0493E8);
    music_start_call(r, stack - CALL);
    wr16(r, G_MUSIC_ON, 0xFF);
    wr16(r, G_MUSIC_PLAYING, rd16(r, G_MUSIC_NUMBER));
}

/* MKLOAD: the effects bank read (from the disk, not rewritten). */
void sound_glang_effects_load(v2r_ctx *r, uint32_t stack)
{
    (void)stack;
    if (sound_off(r)) {
        return;
    }
    v2r_set_a(r, 0, G_EFFECT_BANK_LOAD);
    v2r_call(r, G_EFFECT_BANK_LOAD);
}

/* MOFF: the music stopped. */
void sound_glang_music_stop(v2r_ctx *r, uint32_t stack)
{
    if (sound_off(r)) {
        return;
    }
    v2r_set_a(r, 0, 0x0493FE);
    music_stop_call(r, stack - CALL);
    wr16(r, G_MUSIC_ON, 0);
}

/* MMACHI: waits until track 0 has played the pattern asked for. */
void sound_glang_music_wait(v2r_ctx *r, uint32_t stack)
{
    (void)stack;
    if (sound_off(r)) {
        return;
    }
    for (;;) {
        const uint16_t wanted = rd16(r, G_MUSIC_WAIT);

        v2r_set_d16(r, 0, wanted);
        if ((int16_t)(uint16_t)(wanted - rd16(r, G_PATTERNS)) < 0) {
            return;
        }
        v2r_wait_for_interrupt(r);
    }
}

/* MKOUKA: the effect asked for played (priority $64), in supervisor mode. */
void sound_glang_effect(v2r_ctx *r, uint32_t stack)
{
    (void)stack;
    if (sound_off(r)) {
        return;
    }
    v2r_set_a(r, 0, v2_script_glang.code.enter_supervisor);
    script_enter_supervisor(r, &v2_script_glang);
    wr16(r, G_EFFECT_PRIORITY, 0x64);
    v2r_set_a(r, 0, 0x0496E4);
    effect_play(r);
    v2r_set_a(r, 0, v2_script_glang.code.leave_supervisor);
    script_leave_supervisor(r, &v2_script_glang);
}

/* MFOUT and FMKOUKA: nothing in this driver. */
void sound_glang_nothing(v2r_ctx *r, uint32_t stack)
{
    (void)r;
    (void)stack;
}

/* The driver started, its ADPCM track's bank read (from the disk). */
static void driver_start(v2r_ctx *r, uint32_t stack)
{
    if (sound_off(r)) {
        return;
    }
    v2r_set_a(r, 0, 0x0493DA);
    driver_start_call(r, stack - CALL);
    wr16(r, G_TRACK_BANK_NUMBER, 0);
    v2r_set_a(r, 0, G_TRACK_BANK_LOAD);
    v2r_call(r, G_TRACK_BANK_LOAD);
}

/* Script commands of their own (not in the engine's list): the driver started or stopped. */
static void command_driver_start(v2r_ctx *r)
{
    driver_start(r, v2r_a(r, 7) - CALL);
}

static void command_driver_stop(v2r_ctx *r)
{
    v2r_set_a(r, 0, 0x04941A);
    driver_stop_call(r, v2r_a(r, 7) - CALL);
}

/* A bank of samples: the header read first, its entries packed, the rest read after them. */
typedef struct bank_file {
    uint32_t data;      /* where it is read */
    uint32_t header;    /* bytes of header: $20, then the entries of $14 bytes */
    unsigned entries;
    uint32_t dos_open;  /* the DOS calls of the routine */
    uint32_t dos_header;
    uint32_t dos_rest;
    uint32_t dos_close;
} bank_file;

static const bank_file k_track_bank = {G_TRACK_BANK_DATA, 0x3E0, 48,
                                       0x049446, 0x049468, 0x0494D0, 0x0494DC};
static const bank_file k_effect_bank = {G_EFFECT_BANK, 0x110, 12,
                                        0x04957E, 0x0495A0, 0x049608, 0x049614};

/* _READ of the file being read: so many bytes to an address. */
static void file_read(v2r_ctx *r, uint32_t to, uint32_t bytes, uint32_t call)
{
    v2r_push32(r, bytes);
    v2r_push32(r, to);
    v2r_push16(r, rd16(r, G_FILE_HANDLE));
    v2r_dos(r, call);
    v2r_drop(r, 10);
}

/* _OPEN for reading of the file named by a table, by the number in a word; the handle kept. */
static bool file_open(v2r_ctx *r, uint32_t names, uint32_t number, uint32_t call)
{
    const uint32_t index = (uint16_t)(rd16(r, number) << 2);
    uint32_t handle;

    v2r_set_d(r, 0, index);
    v2r_set_a(r, 1, rd32(r, names + (uint32_t)(int32_t)(int16_t)index));
    v2r_push16(r, 0);
    v2r_push32(r, v2r_a(r, 1));
    handle = v2r_dos(r, call);
    v2r_drop(r, 6);
    wr16(r, G_FILE_HANDLE, (uint16_t)handle);
    return (handle & 0x80000000u) == 0;
}

static void file_close(v2r_ctx *r, uint32_t call)
{
    v2r_push16(r, rd16(r, G_FILE_HANDLE));
    v2r_dos(r, call);
    v2r_drop(r, 2);
}

/*
 * $049428, $049558 (registers kept): the bank of the number MKLOAD set read.
 * Its header first: of its entries, those in use (first byte not 0) are
 * moved down to follow one another, and their offsets lowered by the room
 * the others took; the rest of the file (its size in the header's second
 * long, the header apart) read after the last one kept.
 */
static void bank_load(v2r_ctx *r)
{
    const bank_file *bank = v2r_data(r);
    const registers kept = keep(r);
    uint32_t to = bank->data + 0x20u;
    uint32_t from = to;
    uint32_t moved;
    uint8_t used = 0;
    unsigned count;

    if (!file_open(r, G_BANK_NAMES, G_TRACK_BANK_NUMBER, bank->dos_open)) {
        put_back(r, &kept, ALL_REGISTERS);
        return;
    }
    file_read(r, bank->data, bank->header, bank->dos_header);
    for (unsigned i = 0; i < bank->entries; ++i, from += 0x14u) {
        if (rd8(r, from) == 0) {
            continue;
        }
        if (from != to) {
            for (int b = 0x13; b >= 0; --b) {
                wr8(r, to + (uint32_t)b, rd8(r, from + (uint32_t)b));
            }
        }
        ++used;
        to += 0x14u;
    }
    /* MOVEQ #entries,D1; SUB.B used,D1; MULU.W #$14,D1; then DBRA from used - 1 (byte). */
    moved = (uint32_t)(uint8_t)(bank->entries - used) * 0x14u;
    count = (uint8_t)(used - 1u) + 1u;
    for (uint32_t offset = bank->data + 0x24u; count > 0; --count, offset += 0x14u) {
        wr32(r, offset, rd32(r, offset) - moved);
    }
    file_read(r, to, rd32(r, bank->data + 2u) - bank->header, bank->dos_rest);
    file_close(r, bank->dos_close);
    put_back(r, &kept, ALL_REGISTERS);
}

/*
 * $0494E6: the song of the number MSTART set read (D0 and A1 left as its
 * calls leave them): its first 4 bytes, then the rest of its size (bytes 2-3,
 * low first, the 4 included).
 */
static void song_load(v2r_ctx *r)
{
    uint32_t size;

    if (!file_open(r, G_SONG_NAMES, G_MUSIC_NUMBER, G_DOS_SONG_OPEN)) {
        return;
    }
    file_read(r, G_SONG_SIZE, 4, G_DOS_SONG_SIZE);
    size = (uint16_t)(((uint32_t)rd8(r, G_SONG_SIZE + 3u) << 8 | rd8(r, G_SONG_SIZE + 2u)) - 4u);
    v2r_set_d(r, 0, size);
    file_read(r, G_SONG_DATA, size, G_DOS_SONG_READ);
    file_close(r, G_DOS_SONG_CLOSE);
}

/* The routines above as the game calls them: their return address on the stack. */
#define AT_STACK(fn)                                                                               \
    static void fn##_routine(v2r_ctx *r)                                                           \
    {                                                                                              \
        fn(r, v2r_a(r, 7));                                                                        \
    }

AT_STACK(song_start)
AT_STACK(song_stop)
AT_STACK(install)
AT_STACK(remove_handlers)
AT_STACK(start_driver)
AT_STACK(driver_start_call)
AT_STACK(music_start_call)
AT_STACK(music_stop_call)
AT_STACK(driver_stop_call)
AT_STACK(sound_glang_music_start)
AT_STACK(sound_glang_effects_load)
AT_STACK(sound_glang_music_stop)
AT_STACK(sound_glang_music_wait)
AT_STACK(sound_glang_effect)
AT_STACK(sound_glang_nothing)
AT_STACK(driver_start)
/* ---------------------------------------------------------------------------------------------
 * The routines
 */

/*
 * The tick handler alone calls the tick of a track, the fade and the
 * routines below them (or a routine that keeps every register): it reads
 * none of the registers they leave but those said, and puts all of them
 * back before its RTE. The routines that start songs likewise.
 */
enum {
    TRACK_SCRATCH = V2R_D0 | V2R_D1 | V2R_D2 | V2R_D3 | V2R_D4 | V2R_D5 | V2R_D6 | V2R_D7 | V2R_A0 |
        V2R_A2,
    PITCH_SCRATCH = V2R_D0 | V2R_D1 | V2R_D2 | V2R_D3 | V2R_D4 | V2R_D6 | V2R_A2,
    FADE_SCRATCH = V2R_D0 | V2R_D1 | V2R_D2 | V2R_D3 | V2R_D4 | V2R_A2 | V2R_A3,
    SONG_SCRATCH = V2R_D0 | V2R_D1 | V2R_D2 | V2R_D5 | V2R_D7 | V2R_A0 | V2R_A3,
    KEY_SCRATCH = V2R_D0 | V2R_D1
};

#define GR(entry, fn, scratch, handler)                                                            \
    {"GLANG", entry, fn##_routine, "glang_" #fn, NULL, scratch, false, 0, handler, false}
#define GN(entry, fn, name, scratch, handler)                                                      \
    {"GLANG", entry, fn##_routine, "glang_" #name, NULL, scratch, false, 0, handler, false}
#define G(entry, run, scratch, handler)                                                            \
    {"GLANG", entry, run, "glang_" #run, NULL, scratch, false, 0, handler, false}

const v2r_routine v2_sound_glang[] = {
    GN(0x0493D6, sound_glang_nothing, nothing, 0, false), /* FMKOUKA's */
    GN(0x0493D8, sound_glang_nothing, nothing, 0, false), /* MFOUT's */
    GR(0x0493DA, driver_start_call, 0, false),
    GR(0x0493E8, music_start_call, 0, false),
    GR(0x0493FE, music_stop_call, 0, false),
    GR(0x04941A, driver_stop_call, 0, false),
    G(0x0496E4, effect_play, 0, false),
    GR(0x0497FC, start_driver, 0, false),
    GR(0x049818, song_start, 0, false),
    GR(0x04986C, song_stop, 0, false),
    G(0x0498A0, silence, 0, false),
    GR(0x0498D8, install, 0, false),
    GR(0x049936, remove_handlers, 0, false),
    G(0x049976, tick, 0, true),
    G(0x0499C2, set_voice, 0, false),
    GR(0x049A96, carriers, 0, false),
    G(0x049AB0, volume_out, 0, false),
    GR(0x049AE2, level, 0, false),
    G(0x049B0A, note_on, 0, false),
    G(0x049BA2, key_off, 0, false),
    G(0x049BB4, adpcm_stop_unless_effect, 0, false),
    GR(0x049BDA, opm_write, 0, false),
    GR(0x049BE2, set_control, 0, false),
    G(0x049C18, song_tracks, SONG_SCRATCH, false),
    G(0x049D00, track_tick, TRACK_SCRATCH, false),
    G(0x049E9E, pitch_out, PITCH_SCRATCH, false),
    G(0x049F2E, next_pattern, 0, false),
    G(0x049FB0, tie, 0, false),
    G(0x049FB8, fade_step, FADE_SCRATCH, false),
    {"GLANG", 0x04A05E, nothing, "glang_lfo_delay_end", NULL, 0, false, 0, false, false},
    G(0x04A060, gate_end, KEY_SCRATCH, false),
    GR(0x04A0EE, enter_supervisor, 0, false),
    GR(0x04A12A, leave_supervisor, 0, false),
    G(0x04A232, adpcm_stop, 0, false),
    G(0x04A268, adpcm_error, 0, true),
    G(0x04A288, adpcm_end, 0, true),
    GN(0x042C80, sound_glang_music_start, music_start, 0, false),
    GN(0x042CC0, sound_glang_effects_load, effects_load, 0, false),
    GN(0x042CD2, sound_glang_music_stop, music_stop, 0, false),
    GN(0x042CF0, sound_glang_music_wait, music_wait, 0, false),
    GN(0x042D08, sound_glang_effect, effect, 0, false),
    GR(0x042D34, driver_start, 0, false),
    G(0x040D6A, command_driver_start, 0, false),
    G(0x040D70, command_driver_stop, 0, false),
    /* Made of DOS calls, never comparable: attached only while the rewrites run. */
    {"GLANG", G_TRACK_BANK_LOAD, bank_load, "glang_track_bank_load", &k_track_bank, 0, false, 0,
     false, true},
    {"GLANG", G_SONG_LOAD, song_load, "glang_song_load", NULL, V2R_D0 | V2R_A1, false, 0, false,
     true},
    {"GLANG", G_EFFECT_BANK_LOAD, bank_load, "glang_effect_bank_load", &k_effect_bank, 0, false, 0,
     false, true},
};

const size_t v2_sound_glang_count = sizeof v2_sound_glang / sizeof v2_sound_glang[0];

/* The start of a sample waits first for the one playing to end (a loop on its first instruction):
 * compared by probes only. */
const v2r_routine v2_sound_glang_probes[] = {G(0x04A170, adpcm_start, 0, false)};

const size_t v2_sound_glang_probes_count =
    sizeof v2_sound_glang_probes / sizeof v2_sound_glang_probes[0];
