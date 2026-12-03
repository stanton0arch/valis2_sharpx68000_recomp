/*
 * Host display built on the SDL renderer. The picture is uploaded to the
 * top-left corner of a streaming texture of the largest size once per
 * presented frame, and that part of the texture is drawn.
 *
 * The artwork is kept as read; whenever the screen shows it at a new size no
 * larger than the file's, it is made smaller to that size (artwork.h) and
 * drawn dot for dot; larger, the renderer scales the picture as read.
 */
#include "frontend/display.h"

#include <SDL3/SDL.h>

#include "base/log.h"
#include "frontend/artwork.h"

#define LOG_TAG "video"

enum { MIN_WINDOW_WIDTH = 320, MIN_WINDOW_HEIGHT = 240 };

struct v2_display {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    SDL_Texture *layer; /* NULL without a layer */
    int max_width;
    int max_height;
    int layer_width;
    int layer_height;
    int aspect_num;
    int aspect_den;
    bool vsync;

    /* The artwork (NULL: none): as read, and made smaller to the size it last took. */
    SDL_Texture *artwork;
    uint32_t *artwork_pixels; /* 0xAARRGGBB */
    int artwork_width;
    int artwork_height;
    SDL_Texture *artwork_shown;
    int shown_width;
    int shown_height;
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
    long long h = (config->window_height > 0) ? config->window_height : config->max_height;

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

    if (config->max_width <= 0 || config->max_height <= 0 || config->aspect_num <= 0 ||
        config->aspect_den <= 0) {
        V2_LOGE(LOG_TAG, "invalid display configuration");
        return NULL;
    }

    display = SDL_calloc(1, sizeof *display);
    if (display == NULL) {
        V2_LOGE(LOG_TAG, "out of memory");
        return NULL;
    }
    display->max_width = config->max_width;
    display->max_height = config->max_height;
    display->aspect_num = config->aspect_num;
    display->aspect_den = config->aspect_den;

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
                          config->max_width, config->max_height);
    if (display->texture == NULL) {
        V2_LOGE(LOG_TAG, "SDL_CreateTexture failed: %s", SDL_GetError());
        goto fail;
    }
    if (!SDL_SetTextureScaleMode(display->texture, SDL_SCALEMODE_PIXELART)) {
        V2_LOGD(LOG_TAG, "pixel-art scaling unavailable, using nearest neighbor");
        SDL_SetTextureScaleMode(display->texture, SDL_SCALEMODE_NEAREST);
    }
    if (config->layer_width > 0 && config->layer_height > 0) {
        display->layer_width = config->layer_width;
        display->layer_height = config->layer_height;
        display->layer =
            SDL_CreateTexture(display->renderer, SDL_PIXELFORMAT_ARGB8888,
                              SDL_TEXTUREACCESS_STREAMING, config->layer_width, config->layer_height);
        if (display->layer == NULL) {
            V2_LOGW(LOG_TAG, "no layer over the picture (the menu): %s", SDL_GetError());
        } else {
            SDL_SetTextureBlendMode(display->layer, SDL_BLENDMODE_BLEND);
            if (!SDL_SetTextureScaleMode(display->layer, SDL_SCALEMODE_PIXELART)) {
                SDL_SetTextureScaleMode(display->layer, SDL_SCALEMODE_NEAREST);
            }
        }
    }

    {
        int px_w = 0;
        int px_h = 0;

        SDL_GetWindowSizeInPixels(display->window, &px_w, &px_h);
        V2_LOGI(LOG_TAG,
                "window %dx%d (%dx%d pixels)%s, renderer %s, vsync %s, pictures up to %dx%d "
                "shown at %d:%d",
                win_w, win_h, px_w, px_h, config->fullscreen ? ", fullscreen" : "",
                v2_display_renderer_name(display), display->vsync ? "on" : "off",
                config->max_width, config->max_height, config->aspect_num, config->aspect_den);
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
    if (display->layer != NULL) {
        SDL_DestroyTexture(display->layer);
    }
    if (display->artwork != NULL) {
        SDL_DestroyTexture(display->artwork);
    }
    if (display->artwork_shown != NULL) {
        SDL_DestroyTexture(display->artwork_shown);
    }
    SDL_free(display->artwork_pixels);
    if (display->renderer != NULL) {
        SDL_DestroyRenderer(display->renderer);
    }
    if (display->window != NULL) {
        SDL_DestroyWindow(display->window);
    }
    SDL_free(display);
}

bool v2_display_load_artwork(v2_display *display, const char *path, int *width, int *height)
{
    SDL_Surface *loaded = SDL_LoadPNG(path);
    SDL_Surface *argb;
    uint32_t *pixels;
    SDL_Texture *texture;

    if (loaded == NULL) {
        V2_LOGW(LOG_TAG, "the start menu's picture %s cannot be read: %s", path, SDL_GetError());
        return false;
    }
    argb = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_ARGB8888);
    SDL_DestroySurface(loaded);
    if (argb == NULL) {
        V2_LOGW(LOG_TAG, "the start menu's picture %s: %s", path, SDL_GetError());
        return false;
    }
    pixels = SDL_malloc((size_t)argb->w * (size_t)argb->h * sizeof *pixels);
    texture = SDL_CreateTexture(display->renderer, SDL_PIXELFORMAT_ARGB8888,
                                SDL_TEXTUREACCESS_STATIC, argb->w, argb->h);
    if (pixels == NULL || texture == NULL) {
        V2_LOGW(LOG_TAG, "the start menu's picture %s: no room for it (%dx%d)", path, argb->w,
                argb->h);
        SDL_free(pixels);
        if (texture != NULL) {
            SDL_DestroyTexture(texture);
        }
        SDL_DestroySurface(argb);
        return false;
    }
    for (int y = 0; y < argb->h; ++y) {
        SDL_memcpy(pixels + (size_t)y * (size_t)argb->w,
                   (const Uint8 *)argb->pixels + (size_t)y * (size_t)argb->pitch,
                   (size_t)argb->w * sizeof *pixels);
    }
    SDL_UpdateTexture(texture, NULL, pixels, argb->w * (int)sizeof *pixels);
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
    if (display->artwork != NULL) {
        SDL_DestroyTexture(display->artwork);
    }
    if (display->artwork_shown != NULL) {
        SDL_DestroyTexture(display->artwork_shown);
        display->artwork_shown = NULL;
    }
    SDL_free(display->artwork_pixels);
    display->artwork = texture;
    display->artwork_pixels = pixels;
    display->artwork_width = argb->w;
    display->artwork_height = argb->h;
    display->shown_width = 0;
    display->shown_height = 0;
    *width = argb->w;
    *height = argb->h;
    V2_LOGI(LOG_TAG, "the start menu's picture: %s, %dx%d", path, argb->w, argb->h);
    SDL_DestroySurface(argb);
    return true;
}

/* The artwork made smaller to w x h (the texture kept until the size changes); false: cannot. */
static bool artwork_at_size(v2_display *display, int w, int h)
{
    uint32_t *pixels;
    SDL_Texture *texture = NULL;

    if (display->artwork_shown != NULL && display->shown_width == w && display->shown_height == h) {
        return true;
    }
    if (w > display->artwork_width || h > display->artwork_height) {
        return false;
    }
    pixels = SDL_malloc((size_t)w * (size_t)h * sizeof *pixels);
    if (pixels != NULL && v2_artwork_scale(display->artwork_pixels, display->artwork_width,
                                           display->artwork_height, pixels, w, h)) {
        texture = SDL_CreateTexture(display->renderer, SDL_PIXELFORMAT_ARGB8888,
                                    SDL_TEXTUREACCESS_STATIC, w, h);
        if (texture != NULL) {
            SDL_UpdateTexture(texture, NULL, pixels, w * (int)sizeof *pixels);
            SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
        }
    }
    SDL_free(pixels);
    if (texture == NULL) {
        return false;
    }
    if (display->artwork_shown != NULL) {
        SDL_DestroyTexture(display->artwork_shown);
    }
    display->artwork_shown = texture;
    display->shown_width = w;
    display->shown_height = h;
    V2_LOGD(LOG_TAG, "the start menu's picture made %dx%d", w, h);
    return true;
}

/* The artwork at its place of the layer, the layer shown in dst. */
static void draw_artwork(v2_display *display, const SDL_FRect *dst, const v2_display_place *at)
{
    const float sx = dst->w / (float)display->layer_width;
    const float sy = dst->h / (float)display->layer_height;
    const float x0 = SDL_roundf(dst->x + (float)at->x * sx);
    const float y0 = SDL_roundf(dst->y + (float)at->y * sy);
    const float x1 = SDL_roundf(dst->x + (float)(at->x + at->width) * sx);
    const float y1 = SDL_roundf(dst->y + (float)(at->y + at->height) * sy);
    const SDL_FRect rect = {x0, y0, x1 - x0, y1 - y0};

    if (rect.w < 1.0f || rect.h < 1.0f) {
        return;
    }
    if (artwork_at_size(display, (int)rect.w, (int)rect.h)) {
        SDL_RenderTexture(display->renderer, display->artwork_shown, NULL, &rect);
    } else {
        SDL_RenderTexture(display->renderer, display->artwork, NULL, &rect);
    }
}

void v2_display_present(v2_display *display, const uint32_t *pixels, int width, int height,
                        int pitch, const uint32_t *layer, const v2_display_place *artwork,
                        const char *const *overlay, int overlay_count)
{
    SDL_Renderer *renderer = display->renderer;
    SDL_Rect area;
    int out_w = 0;
    int out_h = 0;

    area.x = 0;
    area.y = 0;
    area.w = SDL_clamp(width, 1, display->max_width);
    area.h = SDL_clamp(height, 1, display->max_height);
    if (pixels != NULL) {
        SDL_UpdateTexture(display->texture, &area, pixels, pitch * (int)sizeof(uint32_t));
    }
    if (layer != NULL && display->layer != NULL) {
        SDL_UpdateTexture(display->layer, NULL, layer, display->layer_width * (int)sizeof(uint32_t));
    }
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    if (SDL_GetCurrentRenderOutputSize(renderer, &out_w, &out_h) && out_w > 0 && out_h > 0) {
        const SDL_FRect dst = fit_rect(out_w, out_h, display->aspect_num, display->aspect_den);
        SDL_FRect src;

        if (pixels != NULL) {
            src.x = 0.0f;
            src.y = 0.0f;
            src.w = (float)area.w;
            src.h = (float)area.h;
            SDL_RenderTexture(renderer, display->texture, &src, &dst);
        }
        if (layer != NULL && display->layer != NULL) {
            SDL_RenderTexture(renderer, display->layer, NULL, &dst);
        }
        if (artwork != NULL && display->artwork != NULL && display->layer_width > 0 &&
            display->layer_height > 0) {
            draw_artwork(display, &dst, artwork);
        }
        draw_overlay(renderer, out_h, overlay, overlay_count);
    }
    SDL_RenderPresent(renderer);
}

void v2_display_set_title(v2_display *display, const char *title)
{
    SDL_SetWindowTitle(display->window, title);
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

void v2_display_set_fullscreen(v2_display *display, bool fullscreen)
{
    if (v2_display_is_fullscreen(display) != fullscreen) {
        v2_display_toggle_fullscreen(display);
    }
}

bool v2_display_is_fullscreen(const v2_display *display)
{
    return (SDL_GetWindowFlags(display->window) & SDL_WINDOW_FULLSCREEN) != 0;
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
