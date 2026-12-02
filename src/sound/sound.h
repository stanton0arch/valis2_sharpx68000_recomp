/*
 * X68000 sound output: the YM2151 (OPM, synthesized by ymfm) and the MSM6258
 * ADPCM voice, mixed into 16-bit stereo at the OPM's own rate of 62500 samples
 * per second (one every 160 CPU cycles).
 *
 * The synthesizer is fed by the machine's sound hooks, which give every OPM
 * register write and every ADPCM sample with the CPU cycle it happens at.
 * v2_sound_render() then produces the sound of the time elapsed so far: each
 * event takes effect at the first output sample at or after its cycle, so the
 * sound keeps the timing of the emulated machine whatever the host does.
 *
 * Mix, as heard at the X68000's audio output, both sources at the same level
 * (0.45 of the full scale each, which leaves 1 dB of headroom):
 *   - the OPM, left and right as its channels set;
 *   - the ADPCM voice, a 12-bit signal held between its samples and scaled to
 *     the same full scale, through a second-order low-pass filter at 6 kHz
 *     (the analog filter behind the voice's converter; its real cutoff is not
 *     documented), then switched to the outputs PPI port C leaves on;
 *   - a high-pass filter of about 10 Hz on the sum (the output capacitors),
 *     which takes away the offset a stopped voice leaves.
 */
#ifndef V2_SOUND_SOUND_H
#define V2_SOUND_SOUND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "machine/machine.h"

enum {
    V2_SOUND_RATE = 62500,           /* output samples per second */
    V2_SOUND_CHANNELS = 2,           /* left, right */
    V2_SOUND_CYCLES_PER_SAMPLE = 160 /* CPU cycles per output sample */
};

typedef struct v2_sound v2_sound;

/* NULL when out of memory. */
v2_sound *v2_sound_create(void);
void v2_sound_destroy(v2_sound *s);

/*
 * Connects the synthesizer to a machine (installs its sound hooks), from the
 * machine's current time on. To be done before the programs start: the OPM
 * starts from its reset state.
 */
void v2_sound_attach(v2_sound *s, v2_machine *m);
void v2_sound_detach(v2_sound *s);

/*
 * Synthesizes the sound up to the machine's sound time. Returns the number of
 * new stereo frames (left, right interleaved 16-bit samples) and points
 * *samples at them; they stay valid until the next call.
 */
size_t v2_sound_render(v2_sound *s, const int16_t **samples);

/*
 * The synthesizer's state (the OPM's, the events not yet heard, the filters),
 * written into a blob; read back over a synthesizer attached to a machine
 * whose own state was read back: the sound then goes on as it would have.
 */
bool v2_sound_save_state(v2_sound *s, v2_blob *b);
bool v2_sound_load_state(v2_sound *s, v2_blob_reader *r);

/* Logs what was produced (duration, peak level, clipped samples). */
void v2_sound_log_summary(const v2_sound *s);

#endif
