/*
 * Host display: a resizable window that shows a CPU-side framebuffer scaled to
 * a fixed display aspect ratio (letterboxed), with an optional text overlay.
 */
#ifndef V2_FRONTEND_DISPLAY_H
#define V2_FRONTEND_DISPLAY_H

#include <stdbool.h>
#include <stdint.h>

typedef struct v2_display v2_display;

typedef struct v2_display_config {
    const char *title;
    int fb_width; /* framebuffer size, in source pixels */
    int fb_height;
    int aspect_num; /* displayed aspect ratio of the whole framebuffer */
    int aspect_den;
    int window_height; /* preferred client height, reduced to fit the desktop */
    bool fullscreen;
    bool vsync;
} v2_display_config;

v2_display *v2_display_create(const v2_display_config *config);
void v2_display_destroy(v2_display *display);

/* Framebuffer of fb_width * fb_height pixels in 0x00RRGGBB format, row-major. */
uint32_t *v2_display_pixels(v2_display *display);
int v2_display_width(const v2_display *display);
int v2_display_height(const v2_display *display);

/* Uploads the framebuffer and shows it; overlay lines are drawn on top of it. */
void v2_display_present(v2_display *display, const char *const *overlay, int overlay_count);

void v2_display_toggle_fullscreen(v2_display *display);
bool v2_display_is_minimized(const v2_display *display);
bool v2_display_has_vsync(const v2_display *display);
const char *v2_display_renderer_name(const v2_display *display);

#endif
