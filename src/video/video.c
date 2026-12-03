/*
 * X68000 video output, drawn one raster line at a time.
 */
#include "video/video.h"

#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"
#include "base/log.h"

#define LOG_TAG "video"

/*
 * A layer pixel: 0 is transparent, anything else is OPAQUE | 0x00RRGGBB, but
 * for a dot of a sprite drawn with an opacity (sprite_alpha.h) over nothing
 * of its own layer: its opacity, 1 to 254, in place of OPAQUE's byte.
 */
#define OPAQUE 0xFF000000u

enum {
    LINE_CAPACITY = V2_VIDEO_MAX_WIDTH + 32, /* room for a sprite past the right edge */
    SPRITES_PER_LINE = 32,                   /* the hardware limit (Sharp documentation) */
    SPRITE_COUNT = 128
};

/* Offsets in the sprite, BG and PCG area ($EB0000-$EBFFFF). */
enum {
    SP_BG0_X = 0x800,
    SP_BG0_Y = 0x802,
    SP_BG1_X = 0x804,
    SP_BG1_Y = 0x806,
    SP_BG_CONTROL = 0x808,
    SP_HDISP = 0x80C,
    SP_VDISP = 0x80E,
    SP_RESOLUTION = 0x810,
    SP_PCG = 0x8000,
    SP_BG_AREA0 = 0xC000, /* BG data area 0, $EBC000 */
    SP_BG_AREA1 = 0xE000  /* BG data area 1, $EBE000 */
};

/*
 * Order of the four 8x8 quarters of a 16x16 pattern in PCG memory: left half
 * (top quarter, then bottom quarter), then right half. Each quarter is 32
 * bytes, 4 bytes per row, high nibble first.
 */
#define PCG_RIGHT_HALF 64u
#define PCG_BOTTOM_HALF 32u

typedef struct geometry {
    int width;       /* logical dots per line */
    int height;      /* logical lines */
    uint32_t vstart; /* displayed raster lines: [vstart, vend) */
    uint32_t vend;
    unsigned scan;   /* raster lines per logical line (2 in 31 kHz 256-line modes) */
    unsigned repeat; /* logical lines per raster line (2 in 15 kHz 512-line modes) */
    int sprite_dx;   /* sprite and BG position adjustment from $EB080C/$EB080E */
    int sprite_dy;
} geometry;

typedef enum warning {
    WARN_1024,
    WARN_SPECIAL_PRIORITY,
    WARN_BUFFER_MODE,
    WARN_COUNT
} warning;

struct v2_video {
    uint32_t *buffer[2]; /* [work] is being drawn, the other one is the last picture */
    unsigned work;
    int picture_width;
    int picture_height;
    uint64_t frames;

    geometry geo;
    bool geometry_known;
    unsigned mode_changes;
    bool frame_open; /* geometry known for the frame being drawn */
    bool published;  /* the frame being drawn was already published */
    bool draw;       /* draw the current frame */
    bool draw_next;
    unsigned layers;

    /* Colour conversion and the palettes of the line being drawn. */
    uint32_t grbi[65536];
    uint32_t graphic_palette[256];
    uint32_t sprite_palette[256]; /* text palette = sprite palette block 0 */

    uint32_t text_line[LINE_CAPACITY];
    uint32_t graphic_line[LINE_CAPACITY];
    uint32_t sprite_line[LINE_CAPACITY];

    const v2_sprite_alpha *alpha; /* the sprites' opacity, or NULL */

    bool warned[WARN_COUNT];

    /* Frames in which the planes of a displayed page were set apart (see check_page_planes). */
    uint64_t split_frames;
    unsigned split_checked_lines; /* lines of the current frame checked ... */
    unsigned split_apart_lines;   /* ... and those with planes apart */
};

/* ---------------------------------------------------------------------------------------------
 * Colours
 */

uint32_t v2_video_grbi_to_rgb(uint16_t c)
{
    /* Each 5-bit channel shifted left once, the intensity bit as the low bit: 6 bits. */
    const unsigned g = ((c >> 10) & 0x3Eu) | (c & 1u);
    const unsigned r = ((c >> 5) & 0x3Eu) | (c & 1u);
    const unsigned b = (c & 0x3Fu);
    const unsigned r8 = r << 2 | r >> 4;
    const unsigned g8 = g << 2 | g >> 4;
    const unsigned b8 = b << 2 | b >> 4;

    return (uint32_t)(r8 << 16 | g8 << 8 | b8);
}

static void load_palettes(v2_video *v, const v2_machine *m)
{
    for (unsigned i = 0; i < 256; ++i) {
        v->graphic_palette[i] = OPAQUE | v->grbi[v2_read_be16(m->palette + 2u * i)];
        v->sprite_palette[i] = OPAQUE | v->grbi[v2_read_be16(m->palette + 0x200u + 2u * i)];
    }
}

static void warn_once(v2_video *v, warning which, const char *message, unsigned value)
{
    if (!v->warned[which]) {
        v->warned[which] = true;
        V2_LOGW(LOG_TAG, "%s (value $%04X): not emulated", message, value);
    }
}

/* ---------------------------------------------------------------------------------------------
 * Geometry
 */

static int clamp_int(int value, int low, int high)
{
    return value < low ? low : (value > high ? high : value);
}

static void compute_geometry(const v2_machine *m, geometry *g)
{
    const uint16_t r20 = m->crtc[20];
    const bool khz31 = (r20 & 0x10u) != 0;
    const unsigned vsize = (r20 >> 2) & 3u;
    const int hstart = m->crtc[2] & 0xFF;
    const int hend = m->crtc[3] & 0xFF;
    uint32_t vstart = m->crtc[6] & 0x3FFu;
    uint32_t vend = m->crtc[7] & 0x3FFu;
    const int hdisp = v2_read_be16(m->sprite + SP_HDISP) & 0xFF;
    const int vdisp = v2_read_be16(m->sprite + SP_VDISP) & 0xFF;

    if (vend > m->raster.total_lines) {
        vend = m->raster.total_lines;
    }
    if (vstart >= vend) {
        vstart = 0;
        vend = 1;
    }
    g->vstart = vstart;
    g->vend = vend;
    g->scan = (khz31 && vsize == 0) ? 2u : 1u;
    g->repeat = (!khz31 && vsize != 0) ? 2u : 1u;
    g->width = clamp_int((hend - hstart) * 8, 8, V2_VIDEO_MAX_WIDTH);
    g->height = clamp_int((int)((vend - vstart + g->scan - 1) / g->scan * g->repeat), 1,
                          V2_VIDEO_MAX_HEIGHT);

    /*
     * The sprite controller has its own display start registers; with the
     * usual settings (H = R02 + 4, V = R06) sprites and BG line up with the
     * other layers. Any difference moves them.
     */
    g->sprite_dx = (hdisp - (hstart + 4)) * 8;
    g->sprite_dy = (vdisp - (int)vstart) / (int)g->scan;
    if (g->sprite_dx < -256 || g->sprite_dx > 256 || g->sprite_dy < -256 || g->sprite_dy > 256) {
        g->sprite_dx = 0;
        g->sprite_dy = 0;
    }
}

static bool same_geometry(const geometry *a, const geometry *b)
{
    return a->width == b->width && a->height == b->height && a->vstart == b->vstart &&
           a->vend == b->vend && a->scan == b->scan && a->repeat == b->repeat &&
           a->sprite_dx == b->sprite_dx && a->sprite_dy == b->sprite_dy;
}

/* Logs the display mode when it changes (a handful of times per session). */
static void log_geometry(v2_video *v, const v2_machine *m, const geometry *g)
{
    if (v->mode_changes < 64) {
        V2_LOGI(LOG_TAG,
                "display %dx%d (%s%s), raster lines %u-%u, CRTC R20 $%04X, video controller "
                "R0 $%04X R1 $%04X R2 $%04X, sprite/BG offset %d,%d",
                g->width, g->height, (m->crtc[20] & 0x10u) ? "31 kHz" : "15 kHz",
                g->scan == 2 ? ", doubled lines" : (g->repeat == 2 ? ", interlaced" : ""),
                g->vstart, g->vend, m->crtc[20], m->vc[0], m->vc[1], m->vc[2], g->sprite_dx,
                g->sprite_dy);
    } else if (v->mode_changes == 64) {
        V2_LOGI(LOG_TAG, "further display mode changes are not logged");
    }
    ++v->mode_changes;
}

/* ---------------------------------------------------------------------------------------------
 * Text layer
 */

static void draw_text(v2_video *v, const v2_machine *m, int y, int width)
{
    const unsigned sx = m->crtc[10] & 0x3FFu;
    const unsigned ty = ((unsigned)y + m->crtc[11]) & 0x3FFu;
    const uint8_t *p0 = m->tvram + ty * 128u;
    const uint8_t *p1 = p0 + 0x20000u;
    const uint8_t *p2 = p0 + 0x40000u;
    const uint8_t *p3 = p0 + 0x60000u;
    uint32_t *out = v->text_line;

    for (int x = 0; x < width; ++x) {
        const unsigned tx = ((unsigned)x + sx) & 0x3FFu;
        const unsigned byte = tx >> 3;
        const unsigned bit = 7u - (tx & 7u);
        const unsigned index = ((p0[byte] >> bit) & 1u) | ((p1[byte] >> bit) & 1u) << 1 |
                               ((p2[byte] >> bit) & 1u) << 2 | ((p3[byte] >> bit) & 1u) << 3;

        out[x] = index != 0 ? v->sprite_palette[index] : 0;
    }
}

/* ---------------------------------------------------------------------------------------------
 * Graphic layer
 */

typedef struct graphic_page {
    unsigned plane;    /* 4-bit plane whose enable bit, priority field and scroll the page uses */
    unsigned shift;    /* position of the page in the GVRAM word */
    unsigned mask;     /* value bits of the page */
    unsigned priority; /* 0 = front */
} graphic_page;

static void sort_pages(graphic_page *pages, unsigned count)
{
    for (unsigned i = 1; i < count; ++i) {
        const graphic_page key = pages[i];
        unsigned j = i;

        while (j > 0 && (pages[j - 1].priority > key.priority ||
                         (pages[j - 1].priority == key.priority && pages[j - 1].plane > key.plane))) {
            pages[j] = pages[j - 1];
            --j;
        }
        pages[j] = key;
    }
}

/*
 * Graphic pages by colour mode: 16 colours, four pages, one nibble each;
 * 256 colours, two pages made of planes 0-1 and 2-3; 65536 colours, one page.
 * A page uses the enable bit (R2), the priority field (R1) and the scroll
 * registers of its first plane.
 */
static void draw_graphics(v2_video *v, const v2_machine *m, int y, int width)
{
    const unsigned mode = m->vc[0] & 3u;
    const uint16_t r1 = m->vc[1];
    const uint16_t r2 = m->vc[2];
    graphic_page pages[4];
    unsigned count = 0;
    uint32_t *out = v->graphic_line;

    if (m->vc[0] & 4u) {
        warn_once(v, WARN_1024, "1024x1024 graphic screen (video controller R0 bit 2)", m->vc[0]);
    }
    switch (mode) {
    case 0:
        for (unsigned n = 0; n < 4; ++n) {
            if (r2 & (1u << n)) {
                pages[count++] = (graphic_page){n, 4u * n, 0xFu, (r1 >> (2u * n)) & 3u};
            }
        }
        break;
    case 3:
        if (r2 & 1u) {
            pages[count++] = (graphic_page){0, 0, 0xFFFFu, 0};
        }
        break;
    default: /* 256 colours (mode 2 is undefined; shown the same way) */
        for (unsigned p = 0; p < 2; ++p) {
            if (r2 & (1u << (2u * p))) {
                pages[count++] = (graphic_page){2u * p, 8u * p, 0xFFu, (r1 >> (4u * p)) & 3u};
            }
        }
        break;
    }
    if (count == 0) {
        memset(out, 0, sizeof(uint32_t) * (size_t)width);
        return;
    }
    sort_pages(pages, count);

    {
        const uint16_t *row[4];
        unsigned sx[4];

        for (unsigned i = 0; i < count; ++i) {
            const unsigned plane = pages[i].plane;
            const unsigned scroll_y = m->crtc[13 + 2 * plane];

            sx[i] = m->crtc[12 + 2 * plane];
            row[i] = m->gvram + ((((unsigned)y + scroll_y) & 0x1FFu) << 9);
        }
        for (int x = 0; x < width; ++x) {
            uint32_t colour = 0;

            for (unsigned i = 0; i < count; ++i) {
                const uint16_t word = row[i][((unsigned)x + sx[i]) & 0x1FFu];
                const unsigned value = (word >> pages[i].shift) & pages[i].mask;

                if (value != 0) {
                    colour = mode == 3 ? (OPAQUE | v->grbi[value]) : v->graphic_palette[value];
                    break;
                }
            }
            out[x] = colour;
        }
    }
}

/*
 * A page of the 256-colour mode is two 4-bit planes, the 65536-colour page all
 * four, and each plane has its own enable bit (R2) and scroll registers. The
 * renderer reads those of the first plane only, which is enough as long as the
 * program sets the planes of a page alike (IOCS _HOME and _VPAGE do). Checked
 * at the end of every displayed line, drawn or not. A frame counts when the
 * planes of a displayed page stay apart on most of its lines: the game writes
 * the registers of the two planes one after the other, and a few lines can end
 * between both writes (longer when an interrupt comes in between), as on the
 * machine. The first frame that counts is logged.
 */
static void check_page_planes(v2_video *v, const v2_machine *m)
{
    const unsigned mode = m->vc[0] & 3u;
    const uint16_t r2 = m->vc[2];
    unsigned group;
    bool apart = false;

    if (mode == 0 || (r2 & 0x0Fu) == 0 || (m->crtc[20] & 0x0800u)) {
        return;
    }
    ++v->split_checked_lines;
    group = mode == 3 ? 4u : 2u;
    for (unsigned first = 0; first < 4; first += group) {
        const unsigned enables = (r2 >> first) & ((1u << group) - 1u);

        if (enables == 0) {
            continue;
        }
        if (enables != (1u << group) - 1u) {
            apart = true;
        }
        for (unsigned plane = first + 1; plane < first + group; ++plane) {
            if (((m->crtc[12 + 2 * plane] ^ m->crtc[12 + 2 * first]) & 0x1FFu) != 0 ||
                ((m->crtc[13 + 2 * plane] ^ m->crtc[13 + 2 * first]) & 0x1FFu) != 0) {
                apart = true;
            }
        }
    }
    if (apart) {
        ++v->split_apart_lines;
    }
}

/* At the end of the displayed lines of a frame: counts it when its pages were split. */
static void end_page_planes(v2_video *v, const v2_machine *m)
{
    const bool split = v->split_apart_lines * 2u > v->split_checked_lines;

    v->split_apart_lines = 0;
    v->split_checked_lines = 0;
    if (!split) {
        return;
    }
    if (v->split_frames++ == 0) {
        V2_LOGW(LOG_TAG,
                "frame %llu: planes of a graphic page set apart (video controller R0 $%04X R2 "
                "$%04X, R12-R19 %u,%u %u,%u %u,%u %u,%u); the picture follows the first plane of "
                "each page",
                (unsigned long long)m->raster.frame, m->vc[0], m->vc[2], m->crtc[12], m->crtc[13],
                m->crtc[14], m->crtc[15], m->crtc[16], m->crtc[17], m->crtc[18], m->crtc[19]);
    }
}

uint64_t v2_video_split_page_frames(const v2_video *v)
{
    return v->split_frames;
}

/* ---------------------------------------------------------------------------------------------
 * Sprite and BG layer
 */

static unsigned pcg16_pixel(const uint8_t *pcg, unsigned pattern, unsigned x, unsigned y)
{
    const uint8_t *p = pcg + pattern * 128u + (x >= 8 ? PCG_RIGHT_HALF : 0u) +
                       (y >= 8 ? PCG_BOTTOM_HALF : 0u) + (y & 7u) * 4u + ((x & 7u) >> 1);

    return (x & 1u) ? (*p & 0xFu) : (unsigned)(*p >> 4);
}

static unsigned pcg8_pixel(const uint8_t *pcg, unsigned pattern, unsigned x, unsigned y)
{
    const uint8_t p = pcg[pattern * 32u + y * 4u + (x >> 1)];

    return (x & 1u) ? (p & 0xFu) : (unsigned)(p >> 4);
}

typedef struct sprite_ref {
    int x;
    unsigned row; /* row of the pattern on this line, flip applied */
    uint16_t attributes;
    unsigned priority;
    unsigned alpha; /* V2_SPRITE_OPAQUE but for a sprite given an opacity */
} sprite_ref;

/* The opacity of sprite I (its words at S): the one given while it still holds the same words. */
static unsigned sprite_alpha(const v2_video *v, const uint8_t *s, unsigned i)
{
    const v2_sprite_alpha *a = v->alpha;

    if (a == NULL || a->alpha[i] == V2_SPRITE_OPAQUE || a->words[i][0] != v2_read_be16(s) ||
        a->words[i][1] != v2_read_be16(s + 2) || a->words[i][2] != v2_read_be16(s + 4)) {
        return V2_SPRITE_OPAQUE;
    }
    return a->alpha[i];
}

/* Sprites on logical line y, by number (sprite 0 first), at most SPRITES_PER_LINE. */
static unsigned select_sprites(const v2_video *v, const v2_machine *m, const geometry *g, int y,
                               sprite_ref *list)
{
    unsigned count = 0;

    for (unsigned i = 0; i < SPRITE_COUNT && count < SPRITES_PER_LINE; ++i) {
        const uint8_t *s = m->sprite + i * 8u;
        const unsigned priority = v2_read_be16(s + 6) & 3u;
        int top;
        int row;

        if (priority == 0) {
            continue;
        }
        top = (int)(v2_read_be16(s + 2) & 0x3FFu) - 16 + g->sprite_dy;
        row = y - top;
        if (row < 0 || row >= 16) {
            continue;
        }
        list[count].attributes = v2_read_be16(s + 4);
        list[count].x = (int)(v2_read_be16(s) & 0x3FFu) - 16 + g->sprite_dx;
        list[count].row = (list[count].attributes & 0x8000u) ? 15u - (unsigned)row : (unsigned)row;
        list[count].priority = priority;
        list[count].alpha = sprite_alpha(v, s, i);
        ++count;
    }
    return count;
}

/* The colour OVER drawn with the opacity ALPHA (0-255) on UNDER: 0x00RRGGBB. */
static uint32_t blend(uint32_t under, uint32_t over, unsigned alpha)
{
    const unsigned rest = 255u - alpha;
    uint32_t out = 0;

    for (unsigned shift = 0; shift < 24; shift += 8) {
        const unsigned u = (under >> shift) & 0xFFu;
        const unsigned o = (over >> shift) & 0xFFu;

        out |= (uint32_t)((u * rest + o * alpha + 127u) / 255u) << shift;
    }
    return out;
}

/*
 * A dot of colour C of a sprite of opacity ALPHA on the dot UNDER of its own
 * layer: blended with it, or, over nothing, kept with its opacity for the
 * layers behind (draw_line).
 */
static uint32_t sprite_over(uint32_t under, uint32_t c, unsigned alpha)
{
    const unsigned under_alpha = under >> 24;

    if (under == 0) {
        return (uint32_t)alpha << 24 | (c & 0x00FFFFFFu);
    }
    if (under_alpha == 0xFFu) {
        return OPAQUE | blend(under, c, alpha);
    }
    /* Over another sprite of its own opacity: the more opaque of the two (seldom seen). */
    return (uint32_t)(alpha > under_alpha ? alpha : under_alpha) << 24 | blend(under, c, alpha);
}

/* Paints the sprites of one priority, highest number first so that sprite 0 ends on top. */
static void paint_sprites(v2_video *v, const v2_machine *m, const sprite_ref *list, unsigned count,
                          unsigned priority, int width)
{
    const uint8_t *pcg = m->sprite + SP_PCG;

    for (unsigned n = count; n-- > 0;) {
        const sprite_ref *s = &list[n];
        const unsigned pattern = s->attributes & 0xFFu;
        const unsigned palette = (s->attributes >> 4) & 0xF0u;
        const bool flip_x = (s->attributes & 0x4000u) != 0;

        if (s->priority != priority || s->x >= width || s->x <= -16 || s->alpha == 0) {
            continue;
        }
        for (unsigned c = 0; c < 16; ++c) {
            const int x = s->x + (int)c;
            unsigned pixel;

            if (x < 0 || x >= width) {
                continue;
            }
            pixel = pcg16_pixel(pcg, pattern, flip_x ? 15u - c : c, s->row);
            if (pixel != 0) {
                const uint32_t colour = v->sprite_palette[palette | pixel];

                v->sprite_line[x] = s->alpha == V2_SPRITE_OPAQUE
                                        ? colour
                                        : sprite_over(v->sprite_line[x], colour, s->alpha);
            }
        }
    }
}

/* Paints BG plane 0 or 1 over the sprite line. */
static void paint_bg(v2_video *v, const v2_machine *m, const geometry *g, unsigned bg, int y,
                     int width)
{
    const uint8_t *sp = m->sprite;
    const uint16_t control = v2_read_be16(sp + SP_BG_CONTROL);
    const unsigned shift = bg * 3u;
    const bool tiles16 = (v2_read_be16(sp + SP_RESOLUTION) & 3u) != 0;
    const unsigned size = tiles16 ? 16u : 8u;
    const unsigned mask = size * 64u - 1u;
    const uint8_t *map = sp + ((((control >> (shift + 1)) & 3u) != 0) ? SP_BG_AREA1 : SP_BG_AREA0);
    const uint8_t *pcg = sp + SP_PCG;
    const unsigned scroll_x = v2_read_be16(sp + (bg != 0 ? SP_BG1_X : SP_BG0_X));
    const unsigned scroll_y = v2_read_be16(sp + (bg != 0 ? SP_BG1_Y : SP_BG0_Y));
    const unsigned by = (unsigned)(y - g->sprite_dy + (int)scroll_y) & mask;
    const uint8_t *map_row = map + (by / size) * 128u;

    if ((control & (1u << shift)) == 0) {
        return;
    }
    /*
     * With the sprite screen 512 dots wide (16x16 tiles), the hardware shows
     * BG0 only: BG1 stays hidden whatever its enable bit (a game may leave it
     * on from a 256-dot screen, as VAL1 does from an act to the cutscene that
     * follows).
     */
    if (bg != 0 && tiles16) {
        return;
    }
    for (int x = 0; x < width; ++x) {
        const unsigned bx = (unsigned)(x - g->sprite_dx + (int)scroll_x) & mask;
        const uint16_t entry = v2_read_be16(map_row + (bx / size) * 2u);
        unsigned cx = bx % size;
        unsigned cy = by % size;
        unsigned pixel;

        if (entry & 0x4000u) {
            cx = size - 1u - cx;
        }
        if (entry & 0x8000u) {
            cy = size - 1u - cy;
        }
        pixel = tiles16 ? pcg16_pixel(pcg, entry & 0xFFu, cx, cy)
                        : pcg8_pixel(pcg, entry & 0xFFu, cx, cy);
        if (pixel != 0) {
            v->sprite_line[x] = v->sprite_palette[((entry >> 4) & 0xF0u) | pixel];
        }
    }
}

/*
 * From back to front: sprites of priority 1, BG1, sprites of priority 2, BG0,
 * sprites of priority 3. Priority 0 hides a sprite.
 */
static void draw_sprites(v2_video *v, const v2_machine *m, const geometry *g, int y, int width)
{
    sprite_ref list[SPRITES_PER_LINE];
    const unsigned count =
        (v->layers & V2_VIDEO_LAYER_SPRITES) ? select_sprites(v, m, g, y, list) : 0;
    const bool bg = (v->layers & V2_VIDEO_LAYER_BG) != 0;

    memset(v->sprite_line, 0, sizeof(uint32_t) * (size_t)width);
    paint_sprites(v, m, list, count, 1, width);
    if (bg) {
        paint_bg(v, m, g, 1, y, width);
    }
    paint_sprites(v, m, list, count, 2, width);
    if (bg) {
        paint_bg(v, m, g, 0, y, width);
    }
    paint_sprites(v, m, list, count, 3, width);
}

/* ---------------------------------------------------------------------------------------------
 * Composition
 */

static const uint32_t k_transparent_line[LINE_CAPACITY];

static unsigned layer_priority(uint16_t r1, unsigned shift)
{
    const unsigned p = (r1 >> shift) & 3u;

    return p == 3 ? 2u : p; /* 3 is not a valid priority; treated as the back */
}

static void draw_line(v2_video *v, const v2_machine *m, int y, uint32_t *out)
{
    const geometry *g = &v->geo;
    const int width = g->width;
    const uint16_t r1 = m->vc[1];
    const uint16_t r2 = m->vc[2];
    const uint16_t r20 = m->crtc[20];
    const uint32_t *layer[3];
    unsigned key[3];
    unsigned count = 0;

    load_palettes(v, m);
    if (r2 & 0xFF00u) {
        warn_once(v, WARN_SPECIAL_PRIORITY,
                  "special priority or translucency (video controller R2 bits 8-15)", r2);
    }
    if (r20 & 0x1800u) {
        warn_once(v, WARN_BUFFER_MODE, "text or graphic VRAM used as a buffer (CRTC R20 bits 11-12)",
                  r20);
    }

    /* Layers sorted front to back; with equal priorities text comes first, then sprites. */
    if ((r2 & 0x20u) && !(r20 & 0x1000u) && (v->layers & V2_VIDEO_LAYER_TEXT)) {
        draw_text(v, m, y, width);
        layer[count] = v->text_line;
        key[count++] = layer_priority(r1, 10) * 4u + 0u;
    }
    if ((r2 & 0x40u) && (v2_read_be16(m->sprite + SP_BG_CONTROL) & 0x200u) &&
        (v->layers & (V2_VIDEO_LAYER_SPRITES | V2_VIDEO_LAYER_BG))) {
        draw_sprites(v, m, g, y, width);
        layer[count] = v->sprite_line;
        key[count++] = layer_priority(r1, 12) * 4u + 1u;
    }
    if ((r2 & 0x0Fu) && !(r20 & 0x0800u) && (v->layers & V2_VIDEO_LAYER_GRAPHICS)) {
        draw_graphics(v, m, y, width);
        layer[count] = v->graphic_line;
        key[count++] = layer_priority(r1, 8) * 4u + 2u;
    }
    for (unsigned i = 1; i < count; ++i) {
        for (unsigned j = i; j > 0 && key[j - 1] > key[j]; --j) {
            const unsigned k = key[j];
            const uint32_t *l = layer[j];

            key[j] = key[j - 1];
            layer[j] = layer[j - 1];
            key[j - 1] = k;
            layer[j - 1] = l;
        }
    }
    while (count < 3) {
        layer[count++] = k_transparent_line;
    }
    for (int x = 0; x < width; ++x) {
        unsigned front = 0;
        uint32_t c = layer[0][x];

        if (c == 0) {
            front = 1;
            c = layer[1][x];
            if (c == 0) {
                front = 2;
                c = layer[2][x];
                if (c == 0) {
                    c = v->graphic_palette[0]; /* nothing opaque: graphic colour 0 */
                }
            }
        }
        if (c < OPAQUE) {
            /* A dot of a sprite with an opacity: over the first dot of the layers behind. */
            uint32_t under = 0;

            for (unsigned i = front + 1; i < 3 && under == 0; ++i) {
                under = layer[i][x];
            }
            c = blend(under != 0 ? under : v->graphic_palette[0], c, c >> 24);
        }
        out[x] = c & 0x00FFFFFFu;
    }
}

/* ---------------------------------------------------------------------------------------------
 * Frames
 */

static void publish(v2_video *v)
{
    if (v->published) {
        return;
    }
    v->published = true;
    ++v->frames;
    if (v->draw) {
        v->picture_width = v->geo.width;
        v->picture_height = v->geo.height;
        v->work ^= 1u;
    }
}

static void begin_frame(v2_video *v, const v2_machine *m)
{
    geometry next;

    if (v->frame_open && !v->published) {
        publish(v);
    }
    compute_geometry(m, &next);
    if (!v->geometry_known || !same_geometry(&next, &v->geo)) {
        log_geometry(v, m, &next);
        v->geometry_known = true;
    }
    v->geo = next;
    v->frame_open = true;
    v->published = false;
    v->draw = v->draw_next;
}

static void render_raster(v2_video *v, const v2_machine *m, uint32_t line)
{
    const geometry *g = &v->geo;
    const uint32_t offset = line - g->vstart;
    uint32_t *buffer = v->buffer[v->work];
    int y;

    if (offset % g->scan != 0) {
        return; /* second raster line of a doubled line */
    }
    y = (int)(offset / g->scan * g->repeat);
    if (y >= g->height) {
        return;
    }
    draw_line(v, m, y, buffer + (size_t)y * V2_VIDEO_MAX_WIDTH);
    if (g->repeat == 2 && y + 1 < g->height) {
        memcpy(buffer + (size_t)(y + 1) * V2_VIDEO_MAX_WIDTH,
               buffer + (size_t)y * V2_VIDEO_MAX_WIDTH, sizeof(uint32_t) * (size_t)g->width);
    }
}

void v2_video_line(void *context, const v2_machine *m, uint32_t line)
{
    v2_video *v = context;

    if (line == 0 || !v->frame_open) {
        begin_frame(v, m);
    }
    if (line >= v->geo.vstart && line < v->geo.vend) {
        check_page_planes(v, m);
        if (v->draw) {
            render_raster(v, m, line);
        }
    }
    if (line + 1 == v->geo.vend) {
        end_page_planes(v, m);
        publish(v);
    }
}

void v2_video_draw_frame(v2_video *v, const v2_machine *m)
{
    const bool draw_next = v->draw_next;

    v->draw_next = true;
    begin_frame(v, m);
    for (int y = 0; y < v->geo.height; ++y) {
        draw_line(v, m, y, v->buffer[v->work] + (size_t)y * V2_VIDEO_MAX_WIDTH);
    }
    publish(v);
    v->frame_open = false;
    v->draw_next = draw_next;
}

void v2_video_log_state(const v2_machine *m)
{
    const uint8_t *sp = m->sprite;
    unsigned shown = 0;

    V2_LOGI(LOG_TAG,
            "CRTC R20 $%04X R10-R11 %u,%u R12-R19 %u,%u %u,%u %u,%u %u,%u; video controller R0 "
            "$%04X R1 $%04X R2 $%04X",
            m->crtc[20], m->crtc[10], m->crtc[11], m->crtc[12], m->crtc[13], m->crtc[14],
            m->crtc[15], m->crtc[16], m->crtc[17], m->crtc[18], m->crtc[19], m->vc[0], m->vc[1],
            m->vc[2]);
    V2_LOGI(LOG_TAG,
            "palette entry 0: graphics $%04X, text $%04X, sprites (block 1) $%04X; graphics "
            "entries 1-3 $%04X $%04X $%04X",
            v2_read_be16(m->palette), v2_read_be16(m->palette + 0x200),
            v2_read_be16(m->palette + 0x220), v2_read_be16(m->palette + 2),
            v2_read_be16(m->palette + 4), v2_read_be16(m->palette + 6));
    V2_LOGI(LOG_TAG, "BG control $%04X, BG0 scroll %u,%u, BG1 scroll %u,%u, resolution $%04X",
            v2_read_be16(sp + SP_BG_CONTROL), v2_read_be16(sp + SP_BG0_X),
            v2_read_be16(sp + SP_BG0_Y), v2_read_be16(sp + SP_BG1_X), v2_read_be16(sp + SP_BG1_Y),
            v2_read_be16(sp + SP_RESOLUTION));
    for (unsigned i = 0; i < SPRITE_COUNT; ++i) {
        const uint8_t *s = sp + i * 8u;
        const uint16_t attributes = v2_read_be16(s + 4);
        const unsigned priority = v2_read_be16(s + 6) & 3u;

        if (priority == 0) {
            continue;
        }
        ++shown;
        V2_LOGI(LOG_TAG, "sprite %3u: x %4u y %4u pattern %3u palette %2u%s%s priority %u", i,
                v2_read_be16(s) & 0x3FFu, v2_read_be16(s + 2) & 0x3FFu, attributes & 0xFFu,
                (attributes >> 8) & 0xFu, (attributes & 0x4000u) ? " flip-x" : "",
                (attributes & 0x8000u) ? " flip-y" : "", priority);
    }
    V2_LOGI(LOG_TAG, "%u sprites shown", shown);
}

/* ---------------------------------------------------------------------------------------------
 * Life cycle
 */

v2_video *v2_video_create(void)
{
    v2_video *v = calloc(1, sizeof *v);

    if (v == NULL) {
        return NULL;
    }
    for (unsigned i = 0; i < 2; ++i) {
        v->buffer[i] =
            calloc((size_t)V2_VIDEO_MAX_WIDTH * V2_VIDEO_MAX_HEIGHT, sizeof *v->buffer[i]);
        if (v->buffer[i] == NULL) {
            v2_video_destroy(v);
            return NULL;
        }
    }
    for (unsigned c = 0; c < 65536; ++c) {
        v->grbi[c] = v2_video_grbi_to_rgb((uint16_t)c);
    }
    v->picture_width = 512;
    v->picture_height = 512;
    v->draw = true;
    v->draw_next = true;
    v->layers = V2_VIDEO_LAYER_ALL;
    return v;
}

void v2_video_destroy(v2_video *v)
{
    if (v == NULL) {
        return;
    }
    free(v->buffer[0]);
    free(v->buffer[1]);
    free(v);
}

void v2_video_attach(v2_video *v, v2_machine *m)
{
    v->frame_open = false;
    v2_machine_set_line_hook(m, v2_video_line, v);
}

void v2_video_set_drawing(v2_video *v, bool draw)
{
    v->draw_next = draw;
}

void v2_video_set_layers(v2_video *v, unsigned mask)
{
    v->layers = mask & V2_VIDEO_LAYER_ALL;
}

void v2_video_set_sprite_alpha(v2_video *v, const v2_sprite_alpha *alpha)
{
    v->alpha = alpha;
}

const uint32_t *v2_video_picture(const v2_video *v, int *width, int *height, int *pitch)
{
    *width = v->picture_width;
    *height = v->picture_height;
    *pitch = V2_VIDEO_MAX_WIDTH;
    return v->buffer[v->work ^ 1u];
}

uint64_t v2_video_frame_count(const v2_video *v)
{
    return v->frames;
}
