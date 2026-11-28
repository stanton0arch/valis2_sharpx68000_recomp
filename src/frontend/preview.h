/*
 * Raw view of the video memories, a diagnosis aid next to the real picture.
 * Left: graphic page 0 (GVRAM 512x512) decoded with the colour mode of CRTC
 * R20 and the graphic palette. Right: the whole text VRAM (1024x1024) in a
 * fixed palette where every non-zero colour is visible, whatever the text
 * palette holds. Scrolling, priorities, sprites and BG are not applied, so
 * what lies outside the visible area shows too.
 */
#ifndef V2_FRONTEND_PREVIEW_H
#define V2_FRONTEND_PREVIEW_H

#include <stdint.h>

#include "machine/machine.h"

enum { V2_PREVIEW_WIDTH = 1536, V2_PREVIEW_HEIGHT = 1024 };

/* pixels: width * height entries, 0x00RRGGBB; drawn into the top-left 1536x1024. */
void v2_preview_draw(const v2_machine *m, uint32_t *pixels, int width, int height);

#endif
