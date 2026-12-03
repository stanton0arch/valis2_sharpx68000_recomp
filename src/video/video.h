/*
 * X68000 video output: draws the picture line by line from the video memories
 * and registers, as the display circuits do while the raster sweeps the screen.
 *
 * Layers, ordered front to back by the video controller register R1:
 *   text      1024x1024 bitmap of 4 planes (TVRAM), scrolled by CRTC R10/R11,
 *             text palette ($E82200, 16 entries), colour 0 transparent
 *   graphics  512x512 pages in GVRAM shown in 16, 256 or 65536 colours (video
 *             controller R0), page order R1 bits 0-7, page enables R2 bits
 *             0-3, scroll CRTC R12-R19, value 0 transparent
 *   sprites   128 sprites of 16x16 dots and two BG planes of 64x64 tiles (8x8
 *             or 16x16 dots), patterns in PCG memory, 16 palettes of 16
 *             colours from $E82200, colour 0 transparent
 * The layer enables are in R2 (bits 0-3 graphic pages, 5 text, 6 sprites).
 *
 * The visible area comes from the CRTC: horizontal display R02-R03 (8 dots per
 * unit), vertical display R06-R07 (raster lines). In 31 kHz modes with 256
 * lines (R20 bits 3-2 = 0) every logical line is shown on two raster lines;
 * the picture keeps the logical resolution (512x256 for instance) and the host
 * scales it to the 4:3 screen.
 *
 * The renderer is driven by the machine's line hook: each raster line is drawn
 * when it ends, with the registers as they are at that moment, so mid-frame
 * changes (scroll splits, palette changes) appear where the program makes them.
 */
#ifndef V2_VIDEO_VIDEO_H
#define V2_VIDEO_VIDEO_H

#include <stdbool.h>
#include <stdint.h>

#include "machine/machine.h"
#include "video/sprite_alpha.h"

enum { V2_VIDEO_MAX_WIDTH = 1024, V2_VIDEO_MAX_HEIGHT = 1024 };

/* Layers that can be hidden for diagnosis (all shown by default). */
enum {
    V2_VIDEO_LAYER_TEXT = 1u << 0,
    V2_VIDEO_LAYER_GRAPHICS = 1u << 1,
    V2_VIDEO_LAYER_SPRITES = 1u << 2,
    V2_VIDEO_LAYER_BG = 1u << 3,
    V2_VIDEO_LAYER_ALL = 0x0Fu
};

typedef struct v2_video v2_video;

v2_video *v2_video_create(void);
void v2_video_destroy(v2_video *v);

/* Installs the renderer as the line hook of a machine. */
void v2_video_attach(v2_video *v, v2_machine *m);

/* Line hook entry point (see v2_machine_set_line_hook); context is the v2_video. */
void v2_video_line(void *context, const v2_machine *m, uint32_t line);

/*
 * When false, frames go by without being drawn (fast forward) and the last
 * picture stays available. Takes effect at the next frame.
 */
void v2_video_set_drawing(v2_video *v, bool draw);
void v2_video_set_layers(v2_video *v, unsigned mask);
/*
 * The opacity of the sprites, read as they are drawn (sprite_alpha.h); NULL,
 * the default: every sprite opaque, as on the machine.
 */
void v2_video_set_sprite_alpha(v2_video *v, const v2_sprite_alpha *alpha);

/* Last complete picture: 0x00RRGGBB pixels, pitch pixels per row. */
const uint32_t *v2_video_picture(const v2_video *v, int *width, int *height, int *pitch);
/* Pictures completed since creation. */
uint64_t v2_video_frame_count(const v2_video *v);
/*
 * Frames in which a displayed 256- or 65536-colour page had its planes set
 * apart (different enable bits or scroll registers); the picture then follows
 * the first plane of each page, which may differ from the machine.
 */
uint64_t v2_video_split_page_frames(const v2_video *v);

/* Draws a whole frame at once from the current state and makes it the picture. */
void v2_video_draw_frame(v2_video *v, const v2_machine *m);

/* Logs the video registers and the displayed sprites (diagnosis). */
void v2_video_log_state(const v2_machine *m);

/* GRBi colour word (5 bits per channel, shared intensity bit) to 0x00RRGGBB. */
uint32_t v2_video_grbi_to_rgb(uint16_t colour);

#endif
