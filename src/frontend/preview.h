/*
 * Raw view of the video memories, for following the boot before the video
 * hardware is emulated: graphic page 0 decoded with the colour mode of CRTC
 * R20 and the graphic palette, with the text planes on top in the text
 * palette, at 512x512. Scrolling, priorities, sprites and BG are not drawn.
 */
#ifndef V2_FRONTEND_PREVIEW_H
#define V2_FRONTEND_PREVIEW_H

#include <stdint.h>

#include "machine/machine.h"

enum { V2_PREVIEW_WIDTH = 512, V2_PREVIEW_HEIGHT = 512 };

/* pixels: width * height entries, 0x00RRGGBB; drawn into the top-left 512x512. */
void v2_preview_draw(const v2_machine *m, uint32_t *pixels, int width, int height);

#endif
