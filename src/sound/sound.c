/*
 * X68000 sound output: OPM and ADPCM voice mixed at 62500 samples per second.
 */
#include "sound/sound.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "base/log.h"
#include "sound/opm_ymfm.h"

#define LOG_TAG "sound"

enum { OPM_CLOCK_HZ = 4000000 };

/* Equal levels, a little under half of the full scale each: 1 dB of headroom for the filter. */
static const float k_opm_gain = 0.45f;
static const float k_adpcm_gain = 0.45f;
static const float k_adpcm_scale = 16.0f;       /* 12-bit signal to the 16-bit full scale */
static const double k_adpcm_cutoff_hz = 6000.0; /* low-pass filter of the voice */
static const double k_dc_cutoff_hz = 10.0;      /* high-pass filter of the output */

typedef struct opm_event {
    uint64_t cycle;
    uint8_t reg;
    uint8_t value;
} opm_event;

typedef struct adpcm_event {
    uint64_t cycle;
    int16_t signal;
    uint8_t outputs;
} adpcm_event;

/* Second-order low-pass filter (Butterworth, bilinear transform), direct form 1. */
typedef struct biquad {
    float b0, b1, b2, a1, a2;
    float x1, x2, y1, y2;
} biquad;

struct v2_sound {
    v2_machine *m;
    v2_ymfm_opm *opm;

    opm_event *opm_queue;
    size_t opm_count;
    size_t opm_capacity;
    adpcm_event *adpcm_queue;
    size_t adpcm_count;
    size_t adpcm_capacity;
    bool queue_full_logged;

    uint64_t next_cycle; /* CPU cycle of the next output sample */
    int adpcm_signal;
    unsigned adpcm_outputs;
    biquad adpcm_filter;
    float dc_pole;
    float dc_x[2];
    float dc_y[2];

    int32_t *opm_block;
    size_t opm_block_capacity;
    int16_t *out;
    size_t out_capacity; /* in frames */

    /* Statistics */
    uint64_t frames;
    uint64_t clipped;
    int peak;
    uint64_t opm_events;
    uint64_t adpcm_events;
};

static void biquad_lowpass(biquad *f, double cutoff, double rate)
{
    const double w0 = 2.0 * 3.14159265358979323846 * cutoff / rate;
    const double alpha = sin(w0) / (2.0 * 0.70710678118654752440);
    const double c = cos(w0);
    const double a0 = 1.0 + alpha;

    memset(f, 0, sizeof *f);
    f->b0 = (float)((1.0 - c) / 2.0 / a0);
    f->b1 = (float)((1.0 - c) / a0);
    f->b2 = f->b0;
    f->a1 = (float)(-2.0 * c / a0);
    f->a2 = (float)((1.0 - alpha) / a0);
}

static float biquad_run(biquad *f, float x)
{
    const float y = f->b0 * x + f->b1 * f->x1 + f->b2 * f->x2 - f->a1 * f->y1 - f->a2 * f->y2;

    f->x2 = f->x1;
    f->x1 = x;
    f->y2 = f->y1;
    f->y1 = y;
    return y;
}

/* A queue with room for one more item (grown by doubling), or NULL when memory runs out. */
static void *room_for_one(void *queue, size_t count, size_t *capacity, size_t item)
{
    void *bigger;
    size_t wanted;

    if (count < *capacity) {
        return queue;
    }
    wanted = *capacity < 1024 ? 1024 : *capacity * 2;
    bigger = realloc(queue, wanted * item);
    if (bigger != NULL) {
        *capacity = wanted;
    }
    return bigger;
}

static void queue_full(v2_sound *s)
{
    if (!s->queue_full_logged) {
        s->queue_full_logged = true;
        V2_LOGE(LOG_TAG, "out of memory for the sound events: some are lost");
    }
}

static void on_opm_write(void *context, uint64_t cycle, uint8_t reg, uint8_t value)
{
    v2_sound *s = context;
    opm_event *queue = room_for_one(s->opm_queue, s->opm_count, &s->opm_capacity, sizeof *queue);

    if (queue == NULL) {
        queue_full(s);
        return;
    }
    s->opm_queue = queue;
    s->opm_queue[s->opm_count].cycle = cycle;
    s->opm_queue[s->opm_count].reg = reg;
    s->opm_queue[s->opm_count].value = value;
    ++s->opm_count;
    ++s->opm_events;
}

static void on_adpcm_output(void *context, uint64_t cycle, int signal, unsigned outputs)
{
    v2_sound *s = context;
    adpcm_event *queue =
        room_for_one(s->adpcm_queue, s->adpcm_count, &s->adpcm_capacity, sizeof *queue);

    if (queue == NULL) {
        queue_full(s);
        return;
    }
    s->adpcm_queue = queue;
    s->adpcm_queue[s->adpcm_count].cycle = cycle;
    s->adpcm_queue[s->adpcm_count].signal = (int16_t)signal;
    s->adpcm_queue[s->adpcm_count].outputs = (uint8_t)outputs;
    ++s->adpcm_count;
    ++s->adpcm_events;
}

v2_sound *v2_sound_create(void)
{
    v2_sound *s = calloc(1, sizeof *s);

    if (s == NULL) {
        return NULL;
    }
    s->opm = v2_ymfm_opm_create();
    if (s->opm == NULL) {
        free(s);
        return NULL;
    }
    biquad_lowpass(&s->adpcm_filter, k_adpcm_cutoff_hz, V2_SOUND_RATE);
    s->dc_pole = (float)exp(-2.0 * 3.14159265358979323846 * k_dc_cutoff_hz / V2_SOUND_RATE);
    return s;
}

void v2_sound_destroy(v2_sound *s)
{
    if (s == NULL) {
        return;
    }
    v2_sound_detach(s);
    v2_ymfm_opm_destroy(s->opm);
    free(s->opm_queue);
    free(s->adpcm_queue);
    free(s->opm_block);
    free(s->out);
    free(s);
}

void v2_sound_attach(v2_sound *s, v2_machine *m)
{
    v2_machine_sound_hooks hooks;

    v2_sound_detach(s);
    s->m = m;
    s->next_cycle = v2_machine_sound_time(m);
    s->adpcm_signal = m->adpcm.playing ? m->adpcm.decoder.signal : 0;
    s->adpcm_outputs = m->adpcm.outputs;
    hooks.opm_write = on_opm_write;
    hooks.adpcm_output = on_adpcm_output;
    hooks.context = s;
    v2_machine_set_sound_hooks(m, &hooks);
    if (v2_ymfm_opm_sample_rate(s->opm, OPM_CLOCK_HZ) != V2_SOUND_RATE) {
        V2_LOGW(LOG_TAG, "unexpected OPM sample rate %u Hz",
                (unsigned)v2_ymfm_opm_sample_rate(s->opm, OPM_CLOCK_HZ));
    }
}

void v2_sound_detach(v2_sound *s)
{
    if (s->m != NULL) {
        v2_machine_set_sound_hooks(s->m, NULL);
        s->m = NULL;
    }
    s->opm_count = 0;
    s->adpcm_count = 0;
}

static bool reserve(v2_sound *s, size_t frames)
{
    if (frames > s->out_capacity) {
        int16_t *out = realloc(s->out, frames * V2_SOUND_CHANNELS * sizeof *out);
        int32_t *block;

        if (out == NULL) {
            return false;
        }
        s->out = out;
        block = realloc(s->opm_block, frames * V2_SOUND_CHANNELS * sizeof *block);
        if (block == NULL) {
            return false;
        }
        s->opm_block = block;
        s->out_capacity = frames;
        s->opm_block_capacity = frames;
    }
    return true;
}

static int16_t to_sample(v2_sound *s, float value)
{
    long v = lrintf(value);

    if (v > 32767) {
        v = 32767;
        ++s->clipped;
    } else if (v < -32768) {
        v = -32768;
        ++s->clipped;
    }
    if (labs(v) > s->peak) {
        s->peak = (int)labs(v);
    }
    return (int16_t)v;
}

/* Mixes frames [first, first + count) of the output, the ADPCM level staying the same. */
static void mix(v2_sound *s, size_t first, size_t count)
{
    const float level = (float)s->adpcm_signal * k_adpcm_scale;
    const float left_on = (s->adpcm_outputs & V2_ADPCM_LEFT) ? k_adpcm_gain : 0.0f;
    const float right_on = (s->adpcm_outputs & V2_ADPCM_RIGHT) ? k_adpcm_gain : 0.0f;

    v2_ymfm_opm_generate(s->opm, s->opm_block, count);
    for (size_t i = 0; i < count; ++i) {
        const float voice = biquad_run(&s->adpcm_filter, level);
        const float in[2] = {(float)s->opm_block[2 * i] * k_opm_gain + voice * left_on,
                             (float)s->opm_block[2 * i + 1] * k_opm_gain + voice * right_on};
        int16_t *out = &s->out[(first + i) * V2_SOUND_CHANNELS];

        for (unsigned c = 0; c < 2; ++c) {
            const float y = in[c] - s->dc_x[c] + s->dc_pole * s->dc_y[c];

            s->dc_x[c] = in[c];
            s->dc_y[c] = y;
            out[c] = to_sample(s, y);
        }
    }
}

size_t v2_sound_render(v2_sound *s, const int16_t **samples)
{
    uint64_t until;
    size_t total;
    size_t done = 0;
    size_t oi = 0;
    size_t ai = 0;

    *samples = s->out;
    if (s->m == NULL) {
        return 0;
    }
    until = v2_machine_sound_time(s->m);
    if (until < s->next_cycle) {
        return 0;
    }
    /* Every sample at or before the sound time: its events are known. */
    total = (size_t)((until - s->next_cycle) / V2_SOUND_CYCLES_PER_SAMPLE) + 1u;
    if (!reserve(s, total)) {
        V2_LOGE(LOG_TAG, "out of memory for %zu sound frames", total);
        return 0;
    }
    while (done < total) {
        const uint64_t t = s->next_cycle + (uint64_t)done * V2_SOUND_CYCLES_PER_SAMPLE;
        uint64_t next_event = UINT64_MAX;
        size_t count = total - done;

        while (oi < s->opm_count && s->opm_queue[oi].cycle <= t) {
            v2_ymfm_opm_write(s->opm, s->opm_queue[oi].reg, s->opm_queue[oi].value);
            ++oi;
        }
        while (ai < s->adpcm_count && s->adpcm_queue[ai].cycle <= t) {
            s->adpcm_signal = s->adpcm_queue[ai].signal;
            s->adpcm_outputs = s->adpcm_queue[ai].outputs;
            ++ai;
        }
        if (oi < s->opm_count) {
            next_event = s->opm_queue[oi].cycle;
        }
        if (ai < s->adpcm_count && s->adpcm_queue[ai].cycle < next_event) {
            next_event = s->adpcm_queue[ai].cycle;
        }
        if (next_event != UINT64_MAX) {
            /* Samples before the next event; at least one, since every event up to t is applied. */
            const uint64_t before =
                (next_event - t + V2_SOUND_CYCLES_PER_SAMPLE - 1u) / V2_SOUND_CYCLES_PER_SAMPLE;

            if (before < count) {
                count = (size_t)before;
            }
        }
        mix(s, done, count);
        done += count;
    }
    s->next_cycle += (uint64_t)total * V2_SOUND_CYCLES_PER_SAMPLE;
    *samples = s->out;
    /* Keep the events still to come (none should be left, as the sound time bounds them). */
    memmove(s->opm_queue, s->opm_queue + oi, (s->opm_count - oi) * sizeof *s->opm_queue);
    s->opm_count -= oi;
    memmove(s->adpcm_queue, s->adpcm_queue + ai, (s->adpcm_count - ai) * sizeof *s->adpcm_queue);
    s->adpcm_count -= ai;
    s->frames += total;
    return total;
}

enum { STATE_VERSION = 1, OPM_STATE_MAX = 64 * 1024 };

static void save_biquad(const biquad *f, v2_blob *b)
{
    const float values[4] = {f->x1, f->x2, f->y1, f->y2};

    for (unsigned i = 0; i < 4; ++i) {
        uint32_t bits;

        memcpy(&bits, &values[i], sizeof bits);
        v2_blob_u32(b, bits);
    }
}

static float get_float(v2_blob_reader *r)
{
    const uint32_t bits = v2_blob_get_u32(r);
    float value;

    memcpy(&value, &bits, sizeof value);
    return value;
}

static void put_float(v2_blob *b, float value)
{
    uint32_t bits;

    memcpy(&bits, &value, sizeof bits);
    v2_blob_u32(b, bits);
}

bool v2_sound_save_state(v2_sound *s, v2_blob *b)
{
    size_t size = 0;
    uint8_t *chip = v2_ymfm_opm_save(s->opm, &size);

    if (chip == NULL) {
        return false;
    }
    v2_blob_u16(b, STATE_VERSION);
    v2_blob_u64(b, s->next_cycle);
    v2_blob_u32(b, (uint32_t)s->adpcm_signal);
    v2_blob_u32(b, s->adpcm_outputs);
    save_biquad(&s->adpcm_filter, b);
    for (unsigned c = 0; c < 2; ++c) {
        put_float(b, s->dc_x[c]);
        put_float(b, s->dc_y[c]);
    }
    v2_blob_u32(b, (uint32_t)s->opm_count);
    for (size_t i = 0; i < s->opm_count; ++i) {
        v2_blob_u64(b, s->opm_queue[i].cycle);
        v2_blob_u8(b, s->opm_queue[i].reg);
        v2_blob_u8(b, s->opm_queue[i].value);
    }
    v2_blob_u32(b, (uint32_t)s->adpcm_count);
    for (size_t i = 0; i < s->adpcm_count; ++i) {
        v2_blob_u64(b, s->adpcm_queue[i].cycle);
        v2_blob_u16(b, (uint16_t)s->adpcm_queue[i].signal);
        v2_blob_u8(b, s->adpcm_queue[i].outputs);
    }
    v2_blob_u32(b, (uint32_t)size);
    v2_blob_bytes(b, chip, size);
    free(chip);
    return !b->failed;
}

bool v2_sound_load_state(v2_sound *s, v2_blob_reader *r)
{
    uint32_t count;
    uint32_t size;
    bool ok;

    if (v2_blob_get_u16(r) != STATE_VERSION) {
        return false;
    }
    s->next_cycle = v2_blob_get_u64(r);
    s->adpcm_signal = (int)(int32_t)v2_blob_get_u32(r);
    s->adpcm_outputs = v2_blob_get_u32(r);
    s->adpcm_filter.x1 = get_float(r);
    s->adpcm_filter.x2 = get_float(r);
    s->adpcm_filter.y1 = get_float(r);
    s->adpcm_filter.y2 = get_float(r);
    for (unsigned c = 0; c < 2; ++c) {
        s->dc_x[c] = get_float(r);
        s->dc_y[c] = get_float(r);
    }
    s->opm_count = 0;
    s->adpcm_count = 0;
    count = v2_blob_get_u32(r);
    for (uint32_t i = 0; i < count && !r->failed; ++i) {
        const uint64_t cycle = v2_blob_get_u64(r);
        const uint8_t reg = v2_blob_get_u8(r);

        on_opm_write(s, cycle, reg, v2_blob_get_u8(r));
    }
    count = v2_blob_get_u32(r);
    for (uint32_t i = 0; i < count && !r->failed; ++i) {
        const uint64_t cycle = v2_blob_get_u64(r);
        const int16_t signal = (int16_t)v2_blob_get_u16(r);

        on_adpcm_output(s, cycle, signal, v2_blob_get_u8(r));
    }
    size = v2_blob_get_u32(r);
    if (r->failed || size > OPM_STATE_MAX || size > r->size - r->at) {
        return false;
    }
    ok = v2_ymfm_opm_restore(s->opm, r->data + r->at, size);
    r->at += size;
    return ok && v2_blob_done(r);
}

void v2_sound_log_summary(const v2_sound *s)
{
    V2_LOGI(LOG_TAG,
            "%.1f s of sound produced (%llu frames at %d Hz), peak level %.1f dBFS, %llu samples "
            "clipped; %llu OPM writes and %llu ADPCM samples synthesized",
            (double)s->frames / V2_SOUND_RATE, (unsigned long long)s->frames, V2_SOUND_RATE,
            s->peak > 0 ? 20.0 * log10((double)s->peak / 32768.0) : -999.0,
            (unsigned long long)s->clipped, (unsigned long long)s->opm_events,
            (unsigned long long)s->adpcm_events);
}
