/*
 * Nothing to see, nothing to hear (blank.h).
 */
#include "frontend/blank.h"

bool v2_picture_black(const uint32_t *pixels, int width, int height, int pitch)
{
    if (pixels == NULL || width <= 0 || height <= 0) {
        return true;
    }
    for (int y = 0; y < height; ++y) {
        const uint32_t *row = pixels + (size_t)y * (size_t)pitch;
        uint32_t lit = 0;

        for (int x = 0; x < width; ++x) {
            lit |= row[x];
        }
        if ((lit & 0x00FFFFFFu) != 0) {
            return false;
        }
    }
    return true;
}

bool v2_sound_silent(const int16_t *samples, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        if (samples[i] > V2_SILENCE_PEAK || samples[i] < -V2_SILENCE_PEAK) {
            return false;
        }
    }
    return true;
}
