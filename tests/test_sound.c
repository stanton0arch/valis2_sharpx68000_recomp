/*
 * Tests of the sound path: MSM6258 decoder, ADPCM voice fed by DMAC channel 3,
 * OPM and ADPCM synthesis, WAV writer.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"
#include "base/fs.h"
#include "base/log.h"
#include "base/wav.h"
#include "machine/machine.h"
#include "machine/msm6258.h"
#include "sound/opm_ymfm.h"
#include "sound/sound.h"
#include "test.h"

enum { EVENTS_MAX = 4096 };

typedef struct recorder {
    uint64_t cycle[EVENTS_MAX];
    int signal[EVENTS_MAX];
    unsigned outputs[EVENTS_MAX];
    unsigned count;
    unsigned opm_writes;
} recorder;

static void record_opm(void *context, uint64_t cycle, uint8_t reg, uint8_t value)
{
    recorder *r = context;

    (void)cycle;
    (void)reg;
    (void)value;
    ++r->opm_writes;
}

static void record_adpcm(void *context, uint64_t cycle, int signal, unsigned outputs)
{
    recorder *r = context;

    if (r->count < EVENTS_MAX) {
        r->cycle[r->count] = cycle;
        r->signal[r->count] = signal;
        r->outputs[r->count] = outputs;
        ++r->count;
    }
}

static void test_decoder(void)
{
    v2_msm6258 d;

    v2_msm6258_reset(&d);
    CHECK(d.signal == 0 && d.step == 0);
    /* Step size 16: 16/8 + 16/4 + 16/2 + 16 = 30, then the step index moves up by 8. */
    CHECK(v2_msm6258_decode(&d, 0x7) == 30 && d.step == 8);
    /* Step size 34, negative: 4 + 8 + 17 + 34 = 63. */
    CHECK(v2_msm6258_decode(&d, 0xF) == -33 && d.step == 16);
    /* Step size 73, smallest sample: 73/8 = 9, the index moves down by 1. */
    CHECK(v2_msm6258_decode(&d, 0x0) == -24 && d.step == 15);
    CHECK(v2_msm6258_decode(&d, 0x9) == -24 - (66 / 8 + 66 / 4) && d.step == 14);

    /* The signal saturates at 12 bits, the step index at 48. */
    v2_msm6258_reset(&d);
    for (int i = 0; i < 40; ++i) {
        v2_msm6258_decode(&d, 0x7);
    }
    CHECK(d.signal == V2_MSM6258_SIGNAL_MAX && d.step == V2_MSM6258_STEPS - 1);
    for (int i = 0; i < 40; ++i) {
        v2_msm6258_decode(&d, 0xF);
    }
    CHECK(d.signal == V2_MSM6258_SIGNAL_MIN);
    /* The step index stays at 0. */
    v2_msm6258_reset(&d);
    CHECK(v2_msm6258_decode(&d, 0x0) == 2 && d.step == 0);
}

/* A machine whose CPU waits in a loop with interrupts masked, the ADPCM voice at 15.6 kHz. */
static v2_machine *quiet_machine(void)
{
    v2_machine *m = calloc(1, sizeof *m);

    if (m == NULL || !v2_machine_create(m, 1024 * 1024)) {
        free(m);
        return NULL;
    }
    m->ram[0x1000] = 0x60; /* bra.s * */
    m->ram[0x1001] = 0xFE;
    m->cpu.pc = 0x1000;
    /* DMAC channel 3 as the system leaves it: memory address counting up, ADPCM data port. */
    v2_bus_write8(m, 0xE840C6, 0x04);
    v2_bus_write32(m, 0xE840D4, 0xE92003);
    return m;
}

static void free_machine(v2_machine *m)
{
    if (m != NULL) {
        v2_machine_destroy(m);
        free(m);
    }
}

static void run_cycles(v2_machine *m, uint64_t cycles)
{
    const uint64_t end = m->cpu.cycles + cycles;

    while (m->cpu.cycles < end && v2_machine_run_line(m)) {
    }
}

static void put_link(v2_machine *m, uint32_t entry, uint32_t address, uint16_t count, uint32_t next)
{
    v2_write_be32(m->ram + entry, address);
    v2_write_be16(m->ram + entry + 4, count);
    v2_write_be32(m->ram + entry + 6, next);
}

/* The game's drivers: a sample, then 32 bytes of silence chained to themselves for ever. */
static void test_link_chain(void)
{
    static recorder rec;
    v2_machine *m = quiet_machine();
    v2_machine_sound_hooks hooks;
    uint32_t mar;

    CHECK(m != NULL);
    if (m == NULL) {
        return;
    }
    memset(&rec, 0, sizeof rec);
    hooks.opm_write = record_opm;
    hooks.adpcm_output = record_adpcm;
    hooks.context = &rec;
    v2_machine_set_sound_hooks(m, &hooks);

    memset(m->ram + 0x80000, 0x77, 4);
    memset(m->ram + 0x80100, 0x08, 32); /* +8, -8, ...: silence */
    put_link(m, 0x90000, 0x80000, 4, 0x9000A);
    put_link(m, 0x9000A, 0x80100, 32, 0x9000A);

    v2_bus_write8(m, 0xE9A005, 0x08); /* both outputs on, divider 512: 640 cycles per sample */
    CHECK(m->adpcm.period == 640 && m->adpcm.outputs == (V2_ADPCM_LEFT | V2_ADPCM_RIGHT));
    v2_bus_write8(m, 0xE840C5, 0x3E); /* link chain, bytes, on request */
    v2_bus_write8(m, 0xE840C0, 0xFF);
    v2_bus_write32(m, 0xE840DC, 0x90000);
    v2_bus_write8(m, 0xE840C7, 0x88);            /* start, interrupt at the end */
    CHECK(rec.count == 1 && rec.signal[0] == 0); /* the outputs switched on */
    rec.count = 0;
    v2_bus_write8(m, 0xE92001, 0x02); /* play */
    CHECK((v2_bus_read8(m, 0xE840C0) & 0x08) != 0);

    /* 100 bytes: the 4 of the sample, then the silence over and over. */
    run_cycles(m, 200u * 640u);
    CHECK(m->dmac.bytes[3] >= 99 && m->dmac.bytes[3] <= 101);
    CHECK((v2_bus_read8(m, 0xE840C0) & 0x88) == 0x08); /* still active, never complete */
    mar = v2_read_be32(&m->dmac.reg[0xCC]);
    CHECK(mar >= 0x80100 && mar <= 0x80120);
    CHECK(m->cpu.irq_level == 0);

    /* Low nibble first: 7 gives 30, then the high 7 gives 30 + 63. */
    CHECK(rec.count >= 198 && rec.count <= 202);
    CHECK(rec.signal[0] == 30 && rec.signal[1] == 93);
    CHECK(rec.cycle[1] - rec.cycle[0] == 640);
    CHECK(rec.outputs[0] == (V2_ADPCM_LEFT | V2_ADPCM_RIGHT));

    /* Right output off (port C bit 0, through the bit set command of the PPI). */
    v2_bus_write8(m, 0xE9A007, 0x01);
    CHECK(m->adpcm.outputs == V2_ADPCM_LEFT);
    CHECK(rec.outputs[rec.count - 1] == V2_ADPCM_LEFT);

    /* Software abort: stopped with an error, no interrupt (the CCR write clears INT). */
    v2_bus_write8(m, 0xE840C7, 0x10);
    CHECK((v2_bus_read8(m, 0xE840C0) & 0x98) == 0x90);
    CHECK(v2_bus_read8(m, 0xE840C1) == 0x11);
    CHECK(m->cpu.irq_level == 0);
    /* Stop: the output falls to 0. */
    v2_bus_write8(m, 0xE92001, 0x01);
    CHECK(!m->adpcm.playing && rec.signal[rec.count - 1] == 0);
    CHECK(m->adpcm.starts == 1);
    v2_machine_set_sound_hooks(m, NULL);
    free_machine(m);
}

/* Array chain: two blocks, then the operation completes with an interrupt. */
static void test_array_chain(void)
{
    v2_machine *m = quiet_machine();
    uint64_t start;

    CHECK(m != NULL);
    if (m == NULL) {
        return;
    }
    v2_write_be32(m->ram + 0x90000, 0x80000);
    v2_write_be16(m->ram + 0x90004, 3);
    v2_write_be32(m->ram + 0x90006, 0x80010);
    v2_write_be16(m->ram + 0x9000A, 5);
    /* 4 MHz clock (OPM register $1B bit 7) and divider 1024: 3.9 kHz, 2560 cycles per sample. */
    v2_bus_write8(m, 0xE90001, 0x1B);
    v2_bus_write8(m, 0xE90003, 0x80);
    v2_bus_write8(m, 0xE9A005, 0x00);
    CHECK(m->adpcm.period == 2560);
    v2_bus_write8(m, 0xE840C5, 0x3A);
    v2_bus_write32(m, 0xE840DC, 0x90000);
    v2_bus_write16(m, 0xE840DA, 2);
    start = m->cpu.cycles;
    v2_bus_write8(m, 0xE840C7, 0x88);
    CHECK(v2_read_be32(&m->dmac.reg[0xCC]) == 0x80000 && v2_read_be16(&m->dmac.reg[0xCA]) == 3);
    run_cycles(m, 7u * 2u * 2560u);
    CHECK((v2_bus_read8(m, 0xE840C0) & 0x88) == 0x08);
    CHECK(v2_read_be32(&m->dmac.reg[0xCC]) > 0x80010); /* in the second block */
    run_cycles(m, 2u * 2u * 2560u);
    CHECK((v2_bus_read8(m, 0xE840C0) & 0x88) == 0x80); /* complete */
    CHECK(m->dmac.bytes[3] == 8);
    CHECK(m->cpu.irq_level == 3);
    CHECK(m->cpu.cycles - start >= 8u * 2u * 2560u);
    v2_bus_write8(m, 0xE840C0, 0xFF);
    CHECK(m->cpu.irq_level == 0);
    free_machine(m);
}

static void opm(v2_machine *m, uint8_t reg, uint8_t value)
{
    v2_bus_write8(m, 0xE90001, reg);
    v2_bus_write8(m, 0xE90003, value);
}

/* Renders a frame of a machine; returns the frames and their samples. */
static size_t render_frame(v2_machine *m, v2_sound *s, const int16_t **samples)
{
    v2_machine_run_frame(m);
    return v2_sound_render(s, samples);
}

/* An A of octave 4 on a 4 MHz OPM: 440 Hz * 4 / 3.579545 = 491.7 Hz. */
static void test_render_opm(void)
{
    v2_machine *m = quiet_machine();
    v2_sound *s = v2_sound_create();
    const int16_t *samples = NULL;
    size_t frames;
    size_t total = 0;
    unsigned crossings = 0;
    double first_crossing = -1.0;
    double last_crossing = -1.0;
    int previous = 0;
    double energy = 0.0;
    bool same_sides = true;
    bool frame_sizes = true;

    CHECK(m != NULL && s != NULL);
    if (m == NULL || s == NULL) {
        free_machine(m);
        v2_sound_destroy(s);
        return;
    }
    v2_sound_attach(s, m);
    opm(m, 0x20, 0xC7); /* both outputs, no feedback, algorithm 7 */
    opm(m, 0x28, 0x4A); /* octave 4, A */
    opm(m, 0x30, 0x00);
    for (unsigned op = 0; op < 4; ++op) {
        const uint8_t o = (uint8_t)(op * 8u);

        opm(m, (uint8_t)(0x40 + o), 0x01);                  /* multiple 1 */
        opm(m, (uint8_t)(0x60 + o), op == 3 ? 0x00 : 0x7F); /* only C2 heard */
        opm(m, (uint8_t)(0x80 + o), 0x1F);                  /* fastest attack */
        opm(m, (uint8_t)(0xA0 + o), 0x00);
        opm(m, (uint8_t)(0xC0 + o), 0x00);
        opm(m, (uint8_t)(0xE0 + o), 0x0F);
    }
    opm(m, 0x08, 0x78); /* key on, channel 0, every operator */
    for (int f = 0; f < 10; ++f) {
        frames = render_frame(m, s, &samples);
        frame_sizes = frame_sizes && frames > 1100 && frames < 1150; /* 55.46 Hz at 62500 Hz */
        for (size_t i = 0; i < frames; ++i) {
            const int left = samples[2 * i];

            same_sides = same_sides && samples[2 * i + 1] == left;
            energy += (double)left * left;
            if (f > 0 && previous < 0 && left >= 0) {
                /* Upward zero crossing, placed between the two samples. */
                const double at = (double)(total + i) - (double)left / (double)(left - previous);

                if (first_crossing < 0.0) {
                    first_crossing = at;
                }
                last_crossing = at;
                ++crossings;
            }
            previous = left;
        }
        total += frames;
    }
    CHECK(frame_sizes);
    CHECK(same_sides);
    /* One operator at full level (about 8190), at 0.45 of the full scale: about 2600 RMS. */
    CHECK(sqrt(energy / (double)total) > 2000.0);
    CHECK(crossings > 50);
    if (crossings > 1) {
        const double frequency =
            (double)(crossings - 1u) * V2_SOUND_RATE / (last_crossing - first_crossing);

        CHECK(frequency > 489.0 && frequency < 494.5);
    }
    v2_sound_destroy(s);
    free_machine(m);
}

/* The ADPCM voice on the left output only. */
static void test_render_adpcm(void)
{
    v2_machine *m = quiet_machine();
    v2_sound *s = v2_sound_create();
    const int16_t *samples = NULL;
    size_t frames;
    int left_peak = 0;
    int right_peak = 0;

    CHECK(m != NULL && s != NULL);
    if (m == NULL || s == NULL) {
        free_machine(m);
        v2_sound_destroy(s);
        return;
    }
    v2_sound_attach(s, m);
    memset(m->ram + 0x80000, 0x77, 64);
    v2_bus_write8(m, 0xE9A005, 0x09); /* right output off, 15.6 kHz */
    v2_bus_write8(m, 0xE840C5, 0x32);
    v2_bus_write32(m, 0xE840CC, 0x80000);
    v2_bus_write16(m, 0xE840CA, 64);
    v2_bus_write8(m, 0xE840C7, 0x80);
    v2_bus_write8(m, 0xE92001, 0x02);
    frames = render_frame(m, s, &samples);
    CHECK(frames > 1100);
    for (size_t i = 0; i < frames; ++i) {
        left_peak = abs(samples[2 * i]) > left_peak ? abs(samples[2 * i]) : left_peak;
        right_peak = abs(samples[2 * i + 1]) > right_peak ? abs(samples[2 * i + 1]) : right_peak;
    }
    /* The signal rises to the 12-bit maximum: 0.45 of the full scale at the output (filtered). */
    CHECK(left_peak > 13500 && left_peak < 16000);
    CHECK(right_peak == 0);
    v2_sound_destroy(s);
    free_machine(m);
}

static void test_wav(void)
{
    static const char path[] = "v2_test_sound.wav";
    const int16_t samples[6] = {1, -1, 1000, -1000, 32767, -32768};
    v2_wav w;
    uint8_t *data = NULL;
    size_t size = 0;

    CHECK(v2_wav_open(&w, path, 62500, 2));
    CHECK(v2_wav_write(&w, samples, 3));
    CHECK(v2_wav_close(&w));
    CHECK(v2_fs_read_file(path, 1024, &data, &size));
    CHECK(size == 44 + 12);
    if (data != NULL && size == 56) {
        CHECK(memcmp(data, "RIFF", 4) == 0 && v2_read_le32(data + 4) == 48);
        CHECK(memcmp(data + 8, "WAVEfmt ", 8) == 0);
        CHECK(v2_read_le16(data + 20) == 1 && v2_read_le16(data + 22) == 2);
        CHECK(v2_read_le32(data + 24) == 62500 && v2_read_le32(data + 28) == 250000);
        CHECK(v2_read_le16(data + 32) == 4 && v2_read_le16(data + 34) == 16);
        CHECK(memcmp(data + 36, "data", 4) == 0 && v2_read_le32(data + 40) == 12);
        CHECK(v2_read_le16(data + 48) == 1000 && v2_read_le16(data + 54) == 0x8000);
    }
    free(data);
    v2_fs_remove_file(path);
}

/*
 * Channel 7 sounding (every operator a carrier, loud, a fast attack), its
 * pitch modulated by the LFO's noise waveform, as the game's sound effects
 * have it; step changes its pitch.
 */
static void opm_writes(v2_ymfm_opm *a, v2_ymfm_opm *b, unsigned step)
{
    static const uint8_t regs[][2] = {
        {0x1B, 0x03}, {0x18, 0xE1}, {0x19, 0xFF}, {0x19, 0x00}, {0x27, 0xC7}, {0x37, 0x00},
        {0x3F, 0x70}, {0x47, 0x01}, {0x4F, 0x01}, {0x57, 0x01}, {0x5F, 0x01}, {0x67, 0x00},
        {0x6F, 0x00}, {0x77, 0x00}, {0x7F, 0x00}, {0x87, 0x1F}, {0x8F, 0x1F}, {0x97, 0x1F},
        {0x9F, 0x1F}, {0xE7, 0x0F}, {0xEF, 0x0F}, {0xF7, 0x0F}, {0xFF, 0x0F}, {0x08, 0x7F},
    };
    const uint8_t pitch = (uint8_t)(0x3A + (step % 5u) * 0x10u);

    for (size_t i = 0; i < sizeof regs / sizeof regs[0]; ++i) {
        v2_ymfm_opm_write(a, regs[i][0], regs[i][1]);
        if (b != NULL) {
            v2_ymfm_opm_write(b, regs[i][0], regs[i][1]);
        }
    }
    v2_ymfm_opm_write(a, 0x2F, pitch);
    if (b != NULL) {
        v2_ymfm_opm_write(b, 0x2F, pitch);
    }
}

/* The OPM's state saved and read back over another chip: the same sound, sample for sample. */
static void test_opm_state(void)
{
    v2_ymfm_opm *a = v2_ymfm_opm_create();
    v2_ymfm_opm *b = v2_ymfm_opm_create();
    int32_t *out_a = malloc(2 * 4096 * sizeof *out_a);
    int32_t *out_b = malloc(2 * 4096 * sizeof *out_b);
    uint8_t *state;
    size_t size = 0;
    unsigned differing = 0;

    CHECK(a != NULL && b != NULL && out_a != NULL && out_b != NULL);
    if (a == NULL || b == NULL || out_a == NULL || out_b == NULL) {
        v2_ymfm_opm_destroy(a);
        v2_ymfm_opm_destroy(b);
        free(out_a);
        free(out_b);
        return;
    }
    for (unsigned step = 0; step < 40; ++step) {
        opm_writes(a, NULL, step);
        v2_ymfm_opm_generate(a, out_a, 1500u + step * 37u);
    }
    state = v2_ymfm_opm_save(a, &size);
    CHECK(state != NULL && v2_ymfm_opm_restore(b, state, size));
    CHECK(state == NULL || !v2_ymfm_opm_restore(b, state, size - 1)); /* not a state */
    if (state != NULL) {
        v2_ymfm_opm_restore(b, state, size);
    }
    for (unsigned step = 40; step < 120; ++step) {
        const size_t n = 500u + (step * 53u) % 3500u;

        opm_writes(a, b, step);
        v2_ymfm_opm_generate(a, out_a, n);
        v2_ymfm_opm_generate(b, out_b, n);
        differing += memcmp(out_a, out_b, 2 * n * sizeof *out_a) != 0 ? 1u : 0u;
    }
    CHECK(differing == 0);
    free(state);
    free(out_a);
    free(out_b);
    v2_ymfm_opm_destroy(a);
    v2_ymfm_opm_destroy(b);
}

void test_sound(void)
{
    const v2_log_level level = v2_log_get_level();

    v2_log_set_level(V2_LOG_OFF);
    test_decoder();
    test_link_chain();
    test_array_chain();
    test_render_opm();
    test_render_adpcm();
    test_wav();
    test_opm_state();
    v2_log_set_level(level);
}
