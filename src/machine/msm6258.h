/*
 * OKI MSM6258 ADPCM decoder.
 *
 * Every 4-bit sample moves a 12-bit signal by a difference taken from the
 * current step size (49 sizes, growing by about 10 % each): the sign bit (bit 3)
 * gives the direction, bits 0-2 the multiple of the step size, and the step
 * index then moves down for small samples and up for large ones. A data byte
 * holds two samples, the low nibble first.
 *
 * The game's samples were encoded for a 12-bit signal: decoded with a 10-bit
 * one, 5 to 23 % of their samples would saturate (against 0.02 to 1.5 %).
 */
#ifndef V2_MACHINE_MSM6258_H
#define V2_MACHINE_MSM6258_H

enum { V2_MSM6258_SIGNAL_MAX = 2047, V2_MSM6258_SIGNAL_MIN = -2048, V2_MSM6258_STEPS = 49 };

typedef struct v2_msm6258 {
    int signal; /* V2_MSM6258_SIGNAL_MIN to V2_MSM6258_SIGNAL_MAX */
    int step;   /* step size index, 0 to V2_MSM6258_STEPS - 1 */
} v2_msm6258;

/* State when playback starts: signal 0, smallest step. */
void v2_msm6258_reset(v2_msm6258 *d);

/* Decodes one 4-bit sample and returns the new signal. */
int v2_msm6258_decode(v2_msm6258 *d, unsigned nibble);

#endif
