/*
 * Host display: a resizable window that shows a picture of variable size
 * scaled to a fixed display aspect ratio (letterboxed), with an optional
 * layer laid over it (a picture of fixed size with an alpha channel: the
 * menu), an optional artwork over the layer (a picture read from a file, at
 * a place of the layer, drawn at the size it takes on the screen: see
 * frontend/artwork.h) and an optional text overlay.
 */
#ifndef V2_FRONTEND_DISPLAY_H
#define V2_FRONTEND_DISPLAY_H

#include <stdbool.h>
#include <stdint.h>

typedef struct v2_display v2_display;

/* A place in the layer, in its pixels. */
typedef struct v2_display_place {
    int x;
    int y;
    int width;
    int height;
} v2_display_place;

typedef struct v2_display_config {
    const char *title;
    int max_width; /* largest picture, in source pixels */
    int max_height;
    int aspect_num; /* displayed aspect ratio of the whole picture */
    int aspect_den;
    int window_height; /* preferred client height, reduced to fit the desktop */
    int layer_width;   /* the layer's size (0: no layer) */
    int layer_height;
    bool fullscreen;
    bool vsync;
} v2_display_config;

v2_display *v2_display_create(const v2_display_config *config);
void v2_display_destroy(v2_display *display);

/*
 * The artwork: a PNG file, read once (its size in *width, *height). False
 * when it cannot be read (logged); the display then has none.
 */
bool v2_display_load_artwork(v2_display *display, const char *path, int *width, int *height);

/*
 * Shows a picture of width x height pixels in 0x00RRGGBB format, pitch
 * pixels per row (NULL: black), stretched to the display aspect ratio; then
 * the layer over it at the same place (0xAARRGGBB, layer_width x
 * layer_height; NULL: none); then the artwork at its place in the layer
 * (NULL: not shown); then overlay lines on top.
 */
void v2_display_present(v2_display *display, const uint32_t *pixels, int width, int height,
                        int pitch, const uint32_t *layer, const v2_display_place *artwork,
                        const char *const *overlay, int overlay_count);

void v2_display_set_title(v2_display *display, const char *title);
void v2_display_toggle_fullscreen(v2_display *display);
void v2_display_set_fullscreen(v2_display *display, bool fullscreen);
bool v2_display_is_fullscreen(const v2_display *display);
bool v2_display_is_minimized(const v2_display *display);
bool v2_display_has_vsync(const v2_display *display);
const char *v2_display_renderer_name(const v2_display *display);

#endif
