/*
 * Nothing to see, nothing to hear: the frames the program need not wait for.
 *
 * The game loads its data, or simply waits, on a black screen in silence;
 * with nothing on the screen and nothing in the sound, the program runs those
 * frames as fast as it can instead of at the machine's frame rate. These two
 * tests tell such a frame: its picture all black, its sound all silent.
 */
#ifndef V2_FRONTEND_BLANK_H
#define V2_FRONTEND_BLANK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The loudest sample still taken for silence (out of 32767): the noise left by the filters. */
enum { V2_SILENCE_PEAK = 64 };

/* True when every pixel (0x00RRGGBB, pitch pixels per row) is black; a picture of no pixel too. */
bool v2_picture_black(const uint32_t *pixels, int width, int height, int pitch);

/* True when no sample (count of them, the channels interleaved) goes beyond V2_SILENCE_PEAK. */
bool v2_sound_silent(const int16_t *samples, size_t count);

#endif
