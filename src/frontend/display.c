/*
 * Host display built on the SDL renderer. The framebuffer lives in system
 * memory and is uploaded to a streaming texture once per presented frame.
 */
#include "frontend/display.h"

#include <SDL3/SDL.h>

#include "base/log.h"

#define LOG_TAG "video"

enum { MIN_WINDOW_WIDTH = 320, MIN_WINDOW_HEIGHT = 240 };

struct v2_display {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    uint32_t *pixels;
    int fb_width;
    int fb_height;
    int aspect_num;
    int aspect_den;
    bool vsync;
};

static void log_displays(void)
{
    int count = 0;
    SDL_DisplayID *ids = SDL_GetDisplays(&count);

    if (ids == NULL) {
        V2_LOGW(LOG_TAG, "cannot enumerate displays: %s", SDL_GetError());
        return;
    }
    for (int i = 0; i < count; ++i) {
        const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(ids[i]);
        const char *name = SDL_GetDisplayName(ids[i]);

        V2_LOGI(LOG_TAG, "display %d: %s, %dx%d @ %.2f Hz, content scale %.2f", i,
                (name != NULL) ? name : "?", (mode != NULL) ? mode->w : 0,
                (mode != NULL) ? mode->h : 0, (mode != NULL) ? (double)mode->refresh_rate : 0.0,
                (double)SDL_GetDisplayContentScale(ids[i]));
    }
    SDL_free(ids);
}

/*
 * Window size honoring the aspect ratio and fitting in 90% of the usable
 * desktop. The preferred height is multiplied by the desktop content scale so
 * that the window keeps the same physical size on high-DPI displays.
 */
static void initial_window_size(const v2_display_config *config, int *width, int *height)
{
    const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    const float content_scale = SDL_GetDisplayContentScale(primary);
    SDL_Rect usable;
    long long h = (config->window_height > 0) ? config->window_height : config->fb_height;

    if (content_scale > 1.0f) {
        h = (long long)((float)h * content_scale);
    }
    if (SDL_GetDisplayUsableBounds(primary, &usable) && usable.w > 0 && usable.h > 0) {
        const long long max_h = (long long)usable.h * 9 / 10;
        const long long max_h_from_w =
            (long long)usable.w * 9 / 10 * config->aspect_den / config->aspect_num;

        if (h > max_h) {
            h = max_h;
        }
        if (h > max_h_from_w) {
            h = max_h_from_w;
        }
    }
    if (h < MIN_WINDOW_HEIGHT) {
        h = MIN_WINDOW_HEIGHT;
    }
    *height = (int)h;
    *width = (int)(h * config->aspect_num / config->aspect_den);
}

/* Largest rectangle of the given aspect ratio centered in the output. */
static SDL_FRect fit_rect(int out_w, int out_h, int aspect_num, int aspect_den)
{
    const float target = (float)aspect_num / (float)aspect_den;
    float w = (float)out_w;
    float h = (float)out_h;
    SDL_FRect rect;

    if (w / h > target) {
        w = SDL_floorf(h * target);
    } else {
        h = SDL_floorf(w / target);
    }
    rect.x = SDL_floorf(((float)out_w - w) * 0.5f);
    rect.y = SDL_floorf(((float)out_h - h) * 0.5f);
    rect.w = w;
    rect.h = h;
    return rect;
}

static void draw_overlay(SDL_Renderer *renderer, int out_h, const char *const *lines, int count)
{
    const float char_size = (float)SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE;
    const float line_height = char_size + 2.0f;
    float scale = SDL_floorf((float)out_h / 300.0f);
    size_t longest = 0;
    SDL_FRect box;

    if (count <= 0) {
        return;
    }
    scale = SDL_clamp(scale, 1.0f, 4.0f);
    for (int i = 0; i < count; ++i) {
        const size_t length = SDL_strlen(lines[i]);
        longest = (length > longest) ? length : longest;
    }

    SDL_SetRenderScale(renderer, scale, scale);
    box.x = 4.0f;
    box.y = 4.0f;
    box.w = (float)longest * char_size + 8.0f;
    box.h = (float)count * line_height + 6.0f;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 176);
    SDL_RenderFillRect(renderer, &box);
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    for (int i = 0; i < count; ++i) {
        SDL_RenderDebugText(renderer, box.x + 4.0f, box.y + 4.0f + (float)i * line_height,
                            lines[i]);
    }
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
}

v2_display *v2_display_create(const v2_display_config *config)
{
    v2_display *display;
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    int win_w = 0;
    int win_h = 0;

    if (config->fb_width <= 0 || config->fb_height <= 0 || config->aspect_num <= 0 ||
        config->aspect_den <= 0) {
        V2_LOGE(LOG_TAG, "invalid display configuration");
        return NULL;
    }

    display = SDL_calloc(1, sizeof *display);
    if (display == NULL) {
        V2_LOGE(LOG_TAG, "out of memory");
        return NULL;
    }
    display->fb_width = config->fb_width;
    display->fb_height = config->fb_height;
    display->aspect_num = config->aspect_num;
    display->aspect_den = config->aspect_den;
    display->pixels =
        SDL_calloc((size_t)config->fb_width * (size_t)config->fb_height, sizeof(uint32_t));
    if (display->pixels == NULL) {
        V2_LOGE(LOG_TAG, "out of memory");
        goto fail;
    }

    log_displays();
    initial_window_size(config, &win_w, &win_h);
    if (config->fullscreen) {
        flags |= SDL_WINDOW_FULLSCREEN;
    }
    display->window = SDL_CreateWindow(config->title, win_w, win_h, flags);
    if (display->window == NULL) {
        V2_LOGE(LOG_TAG, "SDL_CreateWindow failed: %s", SDL_GetError());
        goto fail;
    }
    SDL_SetWindowMinimumSize(display->window, MIN_WINDOW_WIDTH, MIN_WINDOW_HEIGHT);

    display->renderer = SDL_CreateRenderer(display->window, NULL);
    if (display->renderer == NULL) {
        V2_LOGE(LOG_TAG, "SDL_CreateRenderer failed: %s", SDL_GetError());
        goto fail;
    }
    if (config->vsync) {
        display->vsync = SDL_SetRenderVSync(display->renderer, 1);
        if (!display->vsync) {
            V2_LOGW(LOG_TAG, "vsync unavailable (%s), using a 60 Hz timer", SDL_GetError());
        }
    }

    display->texture =
        SDL_CreateTexture(display->renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING,
                          config->fb_width, config->fb_height);
    if (display->texture == NULL) {
        V2_LOGE(LOG_TAG, "SDL_CreateTexture failed: %s", SDL_GetError());
        goto fail;
    }
    if (!SDL_SetTextureScaleMode(display->texture, SDL_SCALEMODE_PIXELART)) {
        V2_LOGD(LOG_TAG, "pixel-art scaling unavailable, using nearest neighbor");
        SDL_SetTextureScaleMode(display->texture, SDL_SCALEMODE_NEAREST);
    }

    {
        int px_w = 0;
        int px_h = 0;

        SDL_GetWindowSizeInPixels(display->window, &px_w, &px_h);
        V2_LOGI(LOG_TAG,
                "window %dx%d (%dx%d pixels)%s, renderer %s, vsync %s, framebuffer %dx%d shown "
                "at %d:%d",
                win_w, win_h, px_w, px_h, config->fullscreen ? ", fullscreen" : "",
                v2_display_renderer_name(display), display->vsync ? "on" : "off", config->fb_width,
                config->fb_height, config->aspect_num, config->aspect_den);
    }
    return display;

fail:
    v2_display_destroy(display);
    return NULL;
}

void v2_display_destroy(v2_display *display)
{
    if (display == NULL) {
        return;
    }
    if (display->texture != NULL) {
        SDL_DestroyTexture(display->texture);
    }
    if (display->renderer != NULL) {
        SDL_DestroyRenderer(display->renderer);
    }
    if (display->window != NULL) {
        SDL_DestroyWindow(display->window);
    }
    SDL_free(display->pixels);
    SDL_free(display);
}

uint32_t *v2_display_pixels(v2_display *display)
{
    return display->pixels;
}

int v2_display_width(const v2_display *display)
{
    return display->fb_width;
}

int v2_display_height(const v2_display *display)
{
    return display->fb_height;
}

void v2_display_present(v2_display *display, const char *const *overlay, int overlay_count)
{
    SDL_Renderer *renderer = display->renderer;
    int out_w = 0;
    int out_h = 0;

    SDL_UpdateTexture(display->texture, NULL, display->pixels,
                      display->fb_width * (int)sizeof(uint32_t));
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    if (SDL_GetCurrentRenderOutputSize(renderer, &out_w, &out_h) && out_w > 0 && out_h > 0) {
        const SDL_FRect dst = fit_rect(out_w, out_h, display->aspect_num, display->aspect_den);

        SDL_RenderTexture(renderer, display->texture, NULL, &dst);
        draw_overlay(renderer, out_h, overlay, overlay_count);
    }
    SDL_RenderPresent(renderer);
}

void v2_display_toggle_fullscreen(v2_display *display)
{
    const bool fullscreen = (SDL_GetWindowFlags(display->window) & SDL_WINDOW_FULLSCREEN) != 0;

    if (SDL_SetWindowFullscreen(display->window, !fullscreen)) {
        V2_LOGI(LOG_TAG, "fullscreen %s", fullscreen ? "off" : "on");
    } else {
        V2_LOGW(LOG_TAG, "cannot change fullscreen state: %s", SDL_GetError());
    }
}

bool v2_display_is_minimized(const v2_display *display)
{
    return (SDL_GetWindowFlags(display->window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)) != 0;
}

bool v2_display_has_vsync(const v2_display *display)
{
    return display->vsync;
}

const char *v2_display_renderer_name(const v2_display *display)
{
    const char *name = SDL_GetRendererName(display->renderer);

    return (name != NULL) ? name : "unknown";
}
