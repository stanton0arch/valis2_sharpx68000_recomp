/*
 * Audio output through SDL3: the sound of each emulated frame is queued and
 * played on the default output device, SDL converting it to the device rate.
 *
 * The emulation is paced by the host clock and the device by its own crystal,
 * so the queue would slowly grow or drain. The playback speed is adjusted by
 * at most 0.3 % (inaudible) to keep about 80 ms queued; a queue grown far too
 * long (after the host stalled) is emptied, and while fast-forwarding nothing
 * is queued beyond the target.
 */
#ifndef V2_FRONTEND_AUDIO_H
#define V2_FRONTEND_AUDIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct v2_audio v2_audio;

/* Opens the default device for 16-bit samples; NULL (reason logged) when there is none. */
v2_audio *v2_audio_open(int rate, int channels, float volume);
void v2_audio_close(v2_audio *a);

/* Queues frames of interleaved samples; fast: the emulation runs faster than real time. */
void v2_audio_queue(v2_audio *a, const int16_t *samples, size_t frames, bool fast);

/* The emulation pauses: the device stops, what was queued is dropped; it starts again when the
 * queue is full again. */
void v2_audio_pause(v2_audio *a);

/* Volume, 0 to 1. */
void v2_audio_set_volume(v2_audio *a, float volume);

#endif
