/*
 * Tests of the video renderer: display geometry, colours, text, graphic,
 * sprite and BG layers, priorities, the sprites' opacity given by the
 * program, and line-by-line drawing.
 */
#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"
#include "machine/machine.h"
#include "test.h"
#include "video/video.h"

enum { RED = 0x07C0, GREEN = 0xF800, BLUE = 0x003E, WHITE = 0xFFFF };

static v2_machine g_machine;
static v2_video *g_video;

static uint32_t rgb(uint16_t grbi)
{
    return v2_video_grbi_to_rgb(grbi);
}

/* 512x256 doubled 31 kHz display (the game's main mode), all layers off. */
static void setup_512x256(v2_machine *m)
{
    static const uint16_t timing[9] = {0x5B, 0x09, 0x11, 0x51, 0x237, 0x05, 0x28, 0x228, 0x1B};

    v2_machine_reset(m);
    for (unsigned i = 0; i < 9; ++i) {
        v2_bus_write16(m, 0xE80000u + 2u * i, timing[i]);
    }
    v2_bus_write16(m, 0xE80028, 0x0111);
    v2_bus_write16(m, 0xE82400, 0x0001); /* 256 colours */
    v2_bus_write16(m, 0xE82500, 0x12E4); /* text, sprites, graphics */
    v2_bus_write16(m, 0xE82600, 0x0000); /* everything off */
    v2_bus_write16(m, 0xEB080C, 0x15);   /* sprite display start H = R02 + 4 */
    v2_bus_write16(m, 0xEB080E, 0x28);   /* sprite display start V = R06 */
    v2_bus_write16(m, 0xEB0810, 0x11);   /* 512 dots: 16x16 BG tiles */
}

static uint32_t pixel(int x, int y)
{
    int width;
    int height;
    int pitch;
    const uint32_t *p = v2_video_picture(g_video, &width, &height, &pitch);

    if (x < 0 || y < 0 || x >= width || y >= height) {
        return 0xDEADBEEF;
    }
    return p[(size_t)y * (size_t)pitch + (size_t)x];
}

static void draw(void)
{
    v2_video_draw_frame(g_video, &g_machine);
}

static void test_colours(void)
{
    CHECK(rgb(0x0000) == 0x000000);
    CHECK(rgb(WHITE) == 0xFFFFFF);
    CHECK(rgb(0xFFFE) == 0xFBFBFB);
    CHECK(rgb(RED) == 0xFB0000);
    CHECK(rgb(GREEN) == 0x00FB00);
    CHECK(rgb(BLUE) == 0x0000FB);
    CHECK(rgb(0x07C1) == 0xFF0404); /* the intensity bit lifts every channel */
}

static void test_geometry(void)
{
    v2_machine *m = &g_machine;
    int width;
    int height;
    int pitch;

    setup_512x256(m);
    draw();
    v2_video_picture(g_video, &width, &height, &pitch);
    CHECK(width == 512 && height == 256 && pitch == V2_VIDEO_MAX_WIDTH);

    v2_bus_write16(m, 0xE80028, 0x0115); /* 512 lines */
    draw();
    v2_video_picture(g_video, &width, &height, &pitch);
    CHECK(width == 512 && height == 512);

    /* 256x256 31 kHz, as the game sets it. */
    v2_bus_write16(m, 0xE80000, 0x2D);
    v2_bus_write16(m, 0xE80004, 0x06);
    v2_bus_write16(m, 0xE80006, 0x26);
    v2_bus_write16(m, 0xE80028, 0x0110);
    draw();
    v2_video_picture(g_video, &width, &height, &pitch);
    CHECK(width == 256 && height == 256);

    /* 256-dot 15 kHz mode of the game: 240 visible lines. */
    v2_bus_write16(m, 0xE80004, 0x00);
    v2_bus_write16(m, 0xE80006, 0x20);
    v2_bus_write16(m, 0xE80008, 0x103);
    v2_bus_write16(m, 0xE8000C, 0x10);
    v2_bus_write16(m, 0xE8000E, 0x100);
    v2_bus_write16(m, 0xE80028, 0x0100);
    draw();
    v2_video_picture(g_video, &width, &height, &pitch);
    CHECK(width == 256 && height == 240);
}

static void set_text_pixel(v2_machine *m, unsigned x, unsigned y, unsigned colour)
{
    for (unsigned plane = 0; plane < 4; ++plane) {
        uint8_t *p = m->tvram + plane * 0x20000u + y * 128u + x / 8u;
        const uint8_t bit = (uint8_t)(0x80u >> (x % 8u));

        *p = (colour & (1u << plane)) ? (uint8_t)(*p | bit) : (uint8_t)(*p & ~bit);
    }
}

static void test_text_layer(void)
{
    v2_machine *m = &g_machine;

    setup_512x256(m);
    v2_bus_write16(m, 0xE8220A, RED); /* text colour 5 */
    set_text_pixel(m, 3, 2, 5);
    set_text_pixel(m, 1023, 2, 5); /* wraps in when scrolled */
    draw();
    CHECK(pixel(3, 2) == 0); /* text screen off */
    v2_bus_write16(m, 0xE82600, 0x20);
    draw();
    CHECK(pixel(3, 2) == rgb(RED));
    CHECK(pixel(4, 2) == 0);
    v2_bus_write16(m, 0xE80014, 1); /* X scroll by one dot */
    draw();
    CHECK(pixel(2, 2) == rgb(RED));
    CHECK(pixel(3, 2) == 0);
    v2_bus_write16(m, 0xE80014, 0x3FF); /* dot 1023 comes in at the left */
    draw();
    CHECK(pixel(0, 2) == rgb(RED));
    CHECK(pixel(4, 2) == rgb(RED));
    v2_bus_write16(m, 0xE80014, 0);
    v2_bus_write16(m, 0xE80016, 2); /* Y scroll */
    draw();
    CHECK(pixel(3, 0) == rgb(RED));
    /* The text layer can be hidden for diagnosis. */
    v2_bus_write16(m, 0xE80016, 0);
    v2_video_set_layers(g_video, V2_VIDEO_LAYER_ALL & ~V2_VIDEO_LAYER_TEXT);
    draw();
    CHECK(pixel(3, 2) == 0);
    v2_video_set_layers(g_video, V2_VIDEO_LAYER_ALL);
}

static void test_graphics_256(void)
{
    v2_machine *m = &g_machine;

    setup_512x256(m);
    v2_bus_write16(m, 0xE82000 + 2 * 0x42, BLUE);
    v2_bus_write16(m, 0xE82000 + 2 * 0x17, GREEN);
    m->gvram[5 * 512 + 10] = 0x1742; /* page 0 $42 (low byte), page 1 $17 (high byte) */
    m->gvram[5 * 512 + 11] = 0x1700; /* page 0 transparent: page 1 shows */
    v2_bus_write16(m, 0xE82600, 0x0003);
    draw();
    CHECK(pixel(10, 5) == rgb(BLUE));
    CHECK(pixel(11, 5) == 0);
    v2_bus_write16(m, 0xE82600, 0x000F);
    draw();
    CHECK(pixel(10, 5) == rgb(BLUE)); /* page 0 in front with R1 = $xxE4 */
    CHECK(pixel(11, 5) == rgb(GREEN));
    v2_bus_write16(m, 0xE82500, 0x124E); /* pages 2-3 (256-colour page 1) in front */
    draw();
    CHECK(pixel(10, 5) == rgb(GREEN));
    v2_bus_write16(m, 0xE82500, 0x12E4);
    v2_bus_write16(m, 0xE8001A, 0x1FF); /* page 0 Y scroll -1: row 5 at line 6 */
    v2_bus_write16(m, 0xE80018, 2);     /* page 0 X scroll 2: column 10 at dot 8 */
    draw();
    CHECK(pixel(8, 6) == rgb(BLUE));
    CHECK(pixel(10, 5) == rgb(GREEN)); /* page 1 does not scroll */
    /* The CPU memory mode (R20) does not change the displayed colour mode (R0). */
    v2_bus_write16(m, 0xE80028, 0x0315);
    v2_bus_write16(m, 0xE80028, 0x0111);
    draw();
    CHECK(pixel(8, 6) == rgb(BLUE));
}

static void test_graphics_16_and_65536(void)
{
    v2_machine *m = &g_machine;

    setup_512x256(m);
    v2_bus_write16(m, 0xE82400, 0x0000); /* 16 colours */
    v2_bus_write16(m, 0xE82002, RED);    /* colour 1 */
    v2_bus_write16(m, 0xE82008, BLUE);   /* colour 4 */
    m->gvram[0] = 0x4001;                /* page 0 colour 1, page 3 colour 4 */
    v2_bus_write16(m, 0xE82600, 0x0009);
    draw();
    CHECK(pixel(0, 0) == rgb(RED));
    v2_bus_write16(m, 0xE82500, 0x121B); /* page 3 priority 0, page 0 priority 3 */
    draw();
    CHECK(pixel(0, 0) == rgb(BLUE));
    v2_bus_write16(m, 0xE82600, 0x0001); /* page 3 off */
    draw();
    CHECK(pixel(0, 0) == rgb(RED));

    v2_bus_write16(m, 0xE82400, 0x0003); /* 65536 colours: the word is the colour */
    m->gvram[1] = GREEN;
    draw();
    CHECK(pixel(1, 0) == rgb(GREEN));
    CHECK(pixel(2, 0) == 0);
}

/* Sets one dot of a 16x16 PCG pattern: left half (top, bottom quarter), then right half. */
static void set_pattern_pixel(v2_machine *m, unsigned pattern, unsigned x, unsigned y,
                              unsigned colour)
{
    uint8_t *p = m->sprite + 0x8000u + pattern * 128u + (x >= 8 ? 64u : 0u) + (y >= 8 ? 32u : 0u) +
                 (y & 7u) * 4u + ((x & 7u) >> 1);

    *p = (x & 1u) ? (uint8_t)((*p & 0xF0u) | colour) : (uint8_t)((*p & 0x0Fu) | colour << 4);
}

static void set_sprite(v2_machine *m, unsigned n, unsigned x, unsigned y, uint16_t attributes,
                       unsigned priority)
{
    const uint32_t base = 0xEB0000u + n * 8u;

    v2_bus_write16(m, base, (uint16_t)x);
    v2_bus_write16(m, base + 2, (uint16_t)y);
    v2_bus_write16(m, base + 4, attributes);
    v2_bus_write16(m, base + 6, (uint16_t)priority);
}

static void test_sprites(void)
{
    v2_machine *m = &g_machine;

    setup_512x256(m);
    v2_bus_write16(m, 0xE82242, RED);   /* block 2 colour 1 */
    v2_bus_write16(m, 0xE82244, GREEN); /* block 2 colour 2 */
    v2_bus_write16(m, 0xE82246, BLUE);  /* block 2 colour 3 */
    set_pattern_pixel(m, 1, 0, 0, 1);
    set_pattern_pixel(m, 1, 8, 0, 2);
    set_pattern_pixel(m, 1, 0, 8, 3);
    set_sprite(m, 0, 16 + 20, 16 + 10, 0x0201, 3);
    draw();
    CHECK(pixel(20, 10) == 0); /* sprite screen off */
    v2_bus_write16(m, 0xE82600, 0x40);
    draw();
    CHECK(pixel(20, 10) == 0); /* display bit of the BG control register off */
    v2_bus_write16(m, 0xEB0808, 0x200);
    draw();
    CHECK(pixel(20, 10) == rgb(RED));
    CHECK(pixel(28, 10) == rgb(GREEN));
    CHECK(pixel(20, 18) == rgb(BLUE));
    CHECK(pixel(21, 10) == 0);

    set_sprite(m, 0, 16 + 20, 16 + 10, 0x4201, 3); /* horizontal flip */
    draw();
    CHECK(pixel(35, 10) == rgb(RED));
    CHECK(pixel(27, 10) == rgb(GREEN));
    set_sprite(m, 0, 16 + 20, 16 + 10, 0x8201, 3); /* vertical flip */
    draw();
    CHECK(pixel(20, 25) == rgb(RED));
    CHECK(pixel(20, 17) == rgb(BLUE));

    /* Two sprites on the same dot: the lower number is in front. */
    v2_bus_write16(m, 0xE82262, WHITE); /* block 3 colour 1 */
    set_sprite(m, 0, 16 + 20, 16 + 10, 0x0201, 1);
    set_sprite(m, 1, 16 + 20, 16 + 10, 0x0301, 1);
    draw();
    CHECK(pixel(20, 10) == rgb(RED));
    set_sprite(m, 0, 16 + 20, 16 + 10, 0x0201, 0); /* priority 0 hides */
    draw();
    CHECK(pixel(20, 10) == rgb(WHITE));

    /*
     * At most 32 sprites on a line, counted by number, on screen or not:
     * sprites 0-31 on line 40, sprite 32 is the 33rd and is dropped.
     */
    for (unsigned n = 0; n < 32; ++n) {
        set_sprite(m, n, 16 + 20 * n, 16 + 40, 0x0201, 3);
    }
    set_sprite(m, 32, 16 + 2, 16 + 40, 0x0301, 3);
    draw();
    CHECK(pixel(0, 40) == rgb(RED));
    CHECK(pixel(20 * 25, 40) == rgb(RED));
    CHECK(pixel(2, 40) == 0);
    set_sprite(m, 31, 16 + 20 * 31, 16 + 40, 0x0201, 0); /* one fewer: sprite 32 shows */
    draw();
    CHECK(pixel(2, 40) == rgb(WHITE));
}

static void test_bg(void)
{
    v2_machine *m = &g_machine;
    uint8_t *tile;

    setup_512x256(m);
    v2_bus_write16(m, 0xEB0810, 0x10);           /* 256 dots: 8x8 tiles */
    v2_bus_write16(m, 0xE82268, BLUE);           /* block 3 colour 4 */
    v2_bus_write16(m, 0xE82242, RED);            /* block 2 colour 1 */
    tile = m->sprite + 0x8000u + 2u * 32u;       /* 8x8 tile 2 */
    tile[0] = 0x40;                              /* dot (0,0) colour 4 */
    v2_bus_write16(m, 0xEBC000 + 2 * 1, 0x0302); /* area 0, column 1, row 0: tile 2, block 3 */
    v2_bus_write16(m, 0xE82600, 0x40);
    v2_bus_write16(m, 0xEB0808, 0x201); /* display, BG0 on area 0 */
    draw();
    CHECK(pixel(8, 0) == rgb(BLUE));
    CHECK(pixel(9, 0) == 0);
    v2_bus_write16(m, 0xEB0800, 8); /* BG0 X scroll */
    draw();
    CHECK(pixel(0, 0) == rgb(BLUE));
    v2_bus_write16(m, 0xEB0800, 0);
    v2_bus_write16(m, 0xEBC002, 0x4302); /* horizontal flip */
    draw();
    CHECK(pixel(15, 0) == rgb(BLUE));
    v2_bus_write16(m, 0xEBC002, 0x0302);
    v2_bus_write16(m, 0xEB0808, 0x203); /* BG0 on area 1: empty */
    draw();
    CHECK(pixel(8, 0) == 0);
    v2_bus_write16(m, 0xEB0808, 0x201);

    /* BG0 is in front of sprites of priority 1 and 2, behind those of priority 3. */
    set_pattern_pixel(m, 1, 0, 0, 1);
    set_sprite(m, 0, 16 + 8, 16, 0x0201, 2);
    draw();
    CHECK(pixel(8, 0) == rgb(BLUE));
    set_sprite(m, 0, 16 + 8, 16, 0x0201, 3);
    draw();
    CHECK(pixel(8, 0) == rgb(RED));
    /* BG layer hidden for diagnosis. */
    set_sprite(m, 0, 16 + 8, 16, 0x0201, 0);
    v2_video_set_layers(g_video, V2_VIDEO_LAYER_ALL & ~V2_VIDEO_LAYER_BG);
    draw();
    CHECK(pixel(8, 0) == 0);
    v2_video_set_layers(g_video, V2_VIDEO_LAYER_ALL);

    /* 16x16 tiles: one PCG pattern per tile. */
    v2_bus_write16(m, 0xEB0810, 0x11);
    set_pattern_pixel(m, 5, 9, 9, 4);
    v2_bus_write16(m, 0xEBC000 + 2 * 1, 0x0305);
    draw();
    CHECK(pixel(16 + 9, 9) == rgb(BLUE));

    /* BG1 shows with 8x8 tiles only: a 512-dot sprite screen has BG0 alone. */
    v2_bus_write16(m, 0xEB0808, 0x208); /* display, BG1 on area 0 */
    draw();
    CHECK(pixel(16 + 9, 9) == 0);
    v2_bus_write16(m, 0xEB0810, 0x10);
    v2_bus_write16(m, 0xEBC000 + 2 * 1, 0x0302);
    draw();
    CHECK(pixel(8, 0) == rgb(BLUE));
}

static void test_priorities(void)
{
    v2_machine *m = &g_machine;

    setup_512x256(m);
    v2_bus_write16(m, 0xE82202, RED);       /* text colour 1 */
    v2_bus_write16(m, 0xE82000 + 2, GREEN); /* graphic colour 1 */
    v2_bus_write16(m, 0xE82242, BLUE);      /* sprite block 2 colour 1 */
    set_text_pixel(m, 0, 0, 1);
    m->gvram[0] = 0x0001;
    set_pattern_pixel(m, 1, 0, 0, 1);
    set_sprite(m, 0, 16, 16, 0x0201, 3);
    v2_bus_write16(m, 0xEB0808, 0x200);
    v2_bus_write16(m, 0xE82600, 0x0063);

    v2_bus_write16(m, 0xE82500, 0x24E4); /* graphics 0, text 1, sprites 2 */
    draw();
    CHECK(pixel(0, 0) == rgb(GREEN));
    v2_bus_write16(m, 0xE82500, 0x21E4); /* text 0 */
    draw();
    CHECK(pixel(0, 0) == rgb(RED));
    v2_bus_write16(m, 0xE82500, 0x09E4); /* sprites 0 */
    draw();
    CHECK(pixel(0, 0) == rgb(BLUE));
    /* Transparent text shows the next layer. */
    set_text_pixel(m, 0, 0, 0);
    v2_bus_write16(m, 0xE82500, 0x12E4); /* text 0, sprites 1, graphics 2 */
    draw();
    CHECK(pixel(0, 0) == rgb(BLUE));
    /* Equal priorities: text in front of sprites, sprites in front of graphics. */
    set_text_pixel(m, 0, 0, 1);
    v2_bus_write16(m, 0xE82500, 0x00E4);
    draw();
    CHECK(pixel(0, 0) == rgb(RED));
    set_text_pixel(m, 0, 0, 0);
    draw();
    CHECK(pixel(0, 0) == rgb(BLUE));
    /* Where nothing is opaque the screen shows graphic colour 0 (white behind the RENO logo). */
    v2_bus_write16(m, 0xE82000, 0xFFFE);
    draw();
    CHECK(pixel(100, 100) == rgb(0xFFFE));
    v2_bus_write16(m, 0xE82600, 0x0000); /* every layer off */
    draw();
    CHECK(pixel(0, 0) == rgb(0xFFFE));
    v2_bus_write16(m, 0xE82000, 0x0000);
}

/* OVER on UNDER with the opacity A (0-255), as the renderer blends a sprite's dot. */
static uint32_t mix(uint32_t under, uint32_t over, unsigned a)
{
    uint32_t out = 0;

    for (unsigned shift = 0; shift < 24; shift += 8) {
        const unsigned u = (under >> shift) & 0xFFu;
        const unsigned o = (over >> shift) & 0xFFu;

        out |= (uint32_t)((u * (255u - a) + o * a + 127u) / 255u) << shift;
    }
    return out;
}

/*
 * A sprite given an opacity (sprite_alpha.h): blended with the dot behind it,
 * of its own layer or of the layers behind, while it holds the words it was
 * given with.
 */
static void test_sprite_alpha(void)
{
    v2_machine *m = &g_machine;
    v2_sprite_alpha alpha;

    setup_512x256(m);
    v2_bus_write16(m, 0xE82000, BLUE);      /* graphic colour 0: where nothing is opaque */
    v2_bus_write16(m, 0xE82000 + 2, GREEN); /* graphic colour 1 */
    v2_bus_write16(m, 0xE82242, RED);       /* sprite block 2 colour 1 */
    v2_bus_write16(m, 0xE82262, WHITE);     /* sprite block 3 colour 1 */
    m->gvram[0] = 0x0001;                   /* graphic dot (0, 0) */
    set_pattern_pixel(m, 1, 0, 0, 1);
    set_pattern_pixel(m, 1, 1, 0, 1);
    set_sprite(m, 0, 16, 16, 0x0201, 3);
    v2_bus_write16(m, 0xEB0808, 0x200);
    v2_bus_write16(m, 0xE82600, 0x0041); /* sprites, graphic page 0; sprites in front */
    memset(&alpha, 0, sizeof alpha);
    memset(alpha.alpha, V2_SPRITE_OPAQUE, sizeof alpha.alpha);
    v2_video_set_sprite_alpha(g_video, &alpha);
    draw();
    CHECK(pixel(0, 0) == rgb(RED) && pixel(1, 0) == rgb(RED));

    /* Half opaque: over the graphic dot, over graphic colour 0 where there is none. */
    alpha.alpha[0] = 128;
    alpha.words[0][0] = 16;
    alpha.words[0][1] = 16;
    alpha.words[0][2] = 0x0201;
    draw();
    CHECK(pixel(0, 0) == mix(rgb(GREEN), rgb(RED), 128));
    CHECK(pixel(1, 0) == mix(rgb(BLUE), rgb(RED), 128));
    /* Over a sprite behind it: blended with that sprite. */
    set_sprite(m, 1, 16, 16, 0x0301, 3);
    draw();
    CHECK(pixel(0, 0) == mix(rgb(WHITE), rgb(RED), 128));
    /* Unseen. */
    alpha.alpha[0] = 0;
    draw();
    CHECK(pixel(0, 0) == rgb(WHITE));
    /* Its words changed (another use of the sprite): opaque again. */
    set_sprite(m, 1, 16, 16, 0x0301, 0);
    set_sprite(m, 0, 16, 16, 0x0202, 3);
    set_pattern_pixel(m, 2, 0, 0, 1);
    draw();
    CHECK(pixel(0, 0) == rgb(RED));
    v2_video_set_sprite_alpha(g_video, NULL);
}

/* Lines drawn one at a time through the line hook, with a register change mid-frame. */
static void test_line_drawing(void)
{
    v2_machine *m = &g_machine;
    const uint64_t frames = v2_video_frame_count(g_video);
    int width;
    int height;
    int pitch;

    setup_512x256(m);
    v2_bus_write16(m, 0xE82000 + 2, RED);
    v2_bus_write16(m, 0xE82000 + 4, GREEN);
    for (unsigned y = 0; y < 256; ++y) {
        m->gvram[y * 512] = 0x0001;
        m->gvram[y * 512 + 0x100] = 0x0002;
    }
    v2_bus_write16(m, 0xE82600, 0x0003);
    for (uint32_t line = 0; line < m->raster.total_lines; ++line) {
        if (line == 0x28 + 2 * 100) {
            v2_bus_write16(m, 0xE80018, 0x100); /* from logical line 100: X scroll by 256 */
        }
        v2_video_line(g_video, m, line);
    }
    v2_video_picture(g_video, &width, &height, &pitch);
    CHECK(v2_video_frame_count(g_video) == frames + 1);
    CHECK(width == 512 && height == 256);
    CHECK(pixel(0, 0) == rgb(RED));
    CHECK(pixel(0, 99) == rgb(RED));
    CHECK(pixel(0, 100) == rgb(GREEN));
    CHECK(pixel(0, 255) == rgb(GREEN));

    /* A frame that is not drawn keeps the previous picture but still counts. */
    v2_video_set_drawing(g_video, false);
    v2_bus_write16(m, 0xE80018, 0);
    for (uint32_t line = 0; line < m->raster.total_lines; ++line) {
        v2_video_line(g_video, m, line);
    }
    CHECK(v2_video_frame_count(g_video) == frames + 2);
    CHECK(pixel(0, 255) == rgb(GREEN));
    v2_video_set_drawing(g_video, true);
}

static void run_frame(v2_machine *m)
{
    for (uint32_t line = 0; line < m->raster.total_lines; ++line) {
        v2_video_line(g_video, m, line);
    }
}

/* Frames where the two planes of a 256-colour page are set apart are counted, drawn or not. */
static void test_page_planes(void)
{
    v2_machine *m = &g_machine;
    uint64_t split;

    setup_512x256(m);
    v2_bus_write16(m, 0xE82600, 0x000F);
    v2_bus_write16(m, 0xE80018, 0x0040);
    v2_bus_write16(m, 0xE8001C, 0x0040); /* page 0: both planes alike */
    v2_bus_write16(m, 0xE80022, 0x0100);
    v2_bus_write16(m, 0xE80026, 0x0100); /* page 1: both planes alike */
    split = v2_video_split_page_frames(g_video);
    run_frame(m);
    CHECK(v2_video_split_page_frames(g_video) == split);

    v2_bus_write16(m, 0xE8001E, 0x0100); /* plane 1 alone moved: page 0 split */
    run_frame(m);
    CHECK(v2_video_split_page_frames(g_video) == split + 1);
    v2_bus_write16(m, 0xE82600, 0x000C); /* page 0 hidden: the split no longer shows */
    run_frame(m);
    CHECK(v2_video_split_page_frames(g_video) == split + 1);
    v2_bus_write16(m, 0xE82600, 0x0004); /* page 1 with one plane enabled */
    v2_video_set_drawing(g_video, false);
    run_frame(m);
    CHECK(v2_video_split_page_frames(g_video) == split + 2);
    v2_video_set_drawing(g_video, true);

    /* A line ending between the writes to the two planes of page 1 does not count. */
    v2_bus_write16(m, 0xE82600, 0x000F);
    v2_bus_write16(m, 0xE8001E, 0x0000);
    for (uint32_t line = 0; line < m->raster.total_lines; ++line) {
        if (line == 0x28 + 2 * 50) {
            v2_bus_write16(m, 0xE80020, 0x0041); /* R16 written, R18 not yet */
        } else if (line == 0x28 + 2 * 50 + 1) {
            v2_bus_write16(m, 0xE80024, 0x0041);
        }
        v2_video_line(g_video, m, line);
    }
    CHECK(v2_video_split_page_frames(g_video) == split + 2);

    v2_bus_write16(m, 0xE82400, 0x0000); /* 16 colours: every plane is a page */
    v2_bus_write16(m, 0xE82600, 0x000F);
    run_frame(m);
    CHECK(v2_video_split_page_frames(g_video) == split + 2);
}

void test_video(void)
{
    if (!v2_machine_create(&g_machine, 1024u * 1024u)) {
        CHECK(!"machine creation");
        return;
    }
    g_video = v2_video_create();
    CHECK(g_video != NULL);
    if (g_video != NULL) {
        test_colours();
        test_geometry();
        test_text_layer();
        test_graphics_256();
        test_graphics_16_and_65536();
        test_sprites();
        test_bg();
        test_priorities();
        test_sprite_alpha();
        test_line_drawing();
        test_page_planes();
        v2_video_destroy(g_video);
    }
    v2_machine_destroy(&g_machine);
}
