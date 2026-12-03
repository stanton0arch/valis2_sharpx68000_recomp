/*
 * The picture shown at the top of the start menu (a PNG file of the folder:
 * the game's artwork), drawn at the size it takes on the screen.
 *
 * The screen shows it smaller than the file holds it: each dot of the screen
 * is then the average of the part of the picture it covers (every pixel
 * counted for the share of it inside the dot), which keeps its fine lines
 * without the shimmer of a picture merely sampled. The alpha is taken into
 * account: a transparent pixel gives the dot none of its colour.
 */
#ifndef V2_FRONTEND_ARTWORK_H
#define V2_FRONTEND_ARTWORK_H

#include <stdbool.h>
#include <stdint.h>

/*
 * The picture src (src_width x src_height, 0xAARRGGBB) made smaller into dst
 * (dst_width x dst_height, the same format), by averaging. False when a size
 * is not positive, dst would be larger than src on either axis (the caller
 * then lets the display scale it up), or memory is short.
 */
bool v2_artwork_scale(const uint32_t *src, int src_width, int src_height, uint32_t *dst,
                      int dst_width, int dst_height);

#endif
