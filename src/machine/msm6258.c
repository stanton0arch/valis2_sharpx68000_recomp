/*
 * OKI MSM6258 ADPCM decoder.
 */
#include "machine/msm6258.h"

/* Step sizes: floor(16 * 1.1^n). */
static const int k_step_size[V2_MSM6258_STEPS] = {
    16,  17,  19,  21,  23,  25,  28,  31,  34,  37,  41,   45,   50,   55,   60,  66,  73,
    80,  88,  97,  107, 118, 130, 143, 157, 173, 190, 209,  230,  253,  279,  307, 337, 371,
    408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552};

static const int k_step_adjust[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

void v2_msm6258_reset(v2_msm6258 *d)
{
    d->signal = 0;
    d->step = 0;
}

int v2_msm6258_decode(v2_msm6258 *d, unsigned nibble)
{
    const int size = k_step_size[d->step];
    int difference = size >> 3;

    if (nibble & 1u) {
        difference += size >> 2;
    }
    if (nibble & 2u) {
        difference += size >> 1;
    }
    if (nibble & 4u) {
        difference += size;
    }
    d->signal += (nibble & 8u) ? -difference : difference;
    if (d->signal > V2_MSM6258_SIGNAL_MAX) {
        d->signal = V2_MSM6258_SIGNAL_MAX;
    } else if (d->signal < V2_MSM6258_SIGNAL_MIN) {
        d->signal = V2_MSM6258_SIGNAL_MIN;
    }
    d->step += k_step_adjust[nibble & 7u];
    if (d->step < 0) {
        d->step = 0;
    } else if (d->step >= V2_MSM6258_STEPS) {
        d->step = V2_MSM6258_STEPS - 1;
    }
    return d->signal;
}
