/*
 * What the program's tutorial shows of a game under way (facts.h).
 */
#include "valis2/facts.h"

#include <string.h>

/* The main program's state of the game: words. */
enum {
    V_STAGE = 0x0975E2,
    V_COUNTER = 0x0975E4,
    V_HEALTH = 0x0975E6,
    V_HEALTH_MAX = 0x0975E8,
    V_ARMOUR = 0x0975EA,
    V_WEAPON = 0x0975EC,
    V_WEAPON_LEVEL = 0x0975EE,
    V_WEAPONS = 0x0975F0, /* by number from 0 (none): set when found */
    V_SUIT = 0x09763A,
    V_SUITS = 0x09763E, /* by number from 0 */
    V_MAGIC = 0x0976CE,
    V_MAGICS = 0x0976D2, /* by number from 0 (none) */
    V_GUARD = 0x0976E6,  /* set: the item against the cursed suit found */
    COUNTER_MAX = 99
};

/* The pictures. */
enum {
    PCG = 0xEB8000, /* the sprite patterns: $80 bytes each, four 8x8 quarters */
    PATTERN_SIZE = 0x80,
    GEM_RED_PATTERN = 0x24,     /* the first pattern of the gem worth one (type $F2) */
    GEM_BLUE_PATTERN = 0x28,    /* and of the one worth ten (type $F1) */
    SPRITE_PALETTES = 0xE82200, /* 16 blocks of 16 colours (GRB words) */
    GEM_PALETTE = 4,
    ICONS = 0x0BA1FE, /* the status bar's icons: 16x16, 4 bits a dot, $80 bytes each */
    ICON_SIZE = 0x80,
    ICON_PALETTE = 0x0BB45A, /* their 16 colours (GRB words); colour 0 drawn as colour 3 */
    ICON_BACK = 3,
    MAGIC_ICONS = 10, /* the weapons' icons first, the magics' from the 11th */
    /*
     * The items' animations, in text VRAM: six patterns each, in the order of
     * the items' types from $1F (the weapons, the suits' parts, the magics,
     * then the health $2D, the high jump $2E, the end of the scene $2F,
     * Valia's item $30); an item on the screen has its frame copied to the
     * sprite patterns.
     */
    ITEM_FRAMES = 0xE5A040,
    ITEM_FRAME_COUNT = 6,
    ITEM_FIRST_TYPE = 0x1F,
    ITEM_HEALTH_TYPE = 0x2D, /* the first item of the tutorial's, the others after it */
    ITEM_PALETTE = 2,
    BAR_BRIGHT = 0xC0 /* the brightest dot of a bar shown in full (white letters) */
};

static uint16_t read16(v2_facts_read read, void *context, uint32_t address)
{
    return (uint16_t)(read(context, address) << 8 | read(context, address + 1u));
}

void v2_facts_clear(v2_facts *f)
{
    memset(f, 0, sizeof *f);
}

void v2_facts_read_state(v2_facts *f, v2_facts_read read, void *context)
{
    const unsigned gems = read16(read, context, V_COUNTER);

    f->known = true;
    f->stage = read16(read, context, V_STAGE);
    f->gems = gems > COUNTER_MAX ? COUNTER_MAX : gems;
    f->health = read16(read, context, V_HEALTH);
    f->health_max = read16(read, context, V_HEALTH_MAX);
    f->armour = read16(read, context, V_ARMOUR);
    f->weapon = read16(read, context, V_WEAPON);
    f->weapon_level = read16(read, context, V_WEAPON_LEVEL);
    f->suit = read16(read, context, V_SUIT);
    f->magic = read16(read, context, V_MAGIC);
    if (f->weapon > V2_FACTS_WEAPONS) {
        f->weapon = 0;
    }
    if (f->suit >= V2_FACTS_SUITS) {
        f->suit = 0;
    }
    if (f->magic > V2_FACTS_MAGICS) {
        f->magic = 0;
    }
    f->weapons[0] = false;
    for (unsigned n = 1; n <= V2_FACTS_WEAPONS; ++n) {
        f->weapons[n] = read16(read, context, V_WEAPONS + 2u * n) != 0;
    }
    for (unsigned n = 0; n < V2_FACTS_SUITS; ++n) {
        f->suits[n] = read16(read, context, V_SUITS + 2u * n) != 0;
    }
    f->magics[0] = false;
    for (unsigned n = 1; n <= V2_FACTS_MAGICS; ++n) {
        f->magics[n] = read16(read, context, V_MAGICS + 2u * n) != 0;
    }
    f->guard = read16(read, context, V_GUARD) != 0;
}

/* A colour of the machine (GRB, 5 bits each) as 0xFFRRGGBB. */
static uint32_t grb_color(uint16_t grb)
{
    const uint32_t g = (grb >> 11) & 31u;
    const uint32_t r = (grb >> 6) & 31u;
    const uint32_t b = (grb >> 1) & 31u;

    return UINT32_C(0xFF000000) | (r * 255u / 31u) << 16 | (g * 255u / 31u) << 8 | (b * 255u / 31u);
}

/*
 * A sprite pattern at an address: its four 8x8 quarters (top left, bottom
 * left, top right, bottom right), 4 bytes a row, the high nibble first;
 * colour 0 see-through. False when it has no dot.
 */
static bool read_pattern(v2_facts_read read, void *context, uint32_t at, const uint32_t palette[16],
                         uint32_t *out)
{
    bool any = false;

    for (unsigned quarter = 0; quarter < 4; ++quarter) {
        const unsigned left = quarter < 2 ? 0 : 8;
        const unsigned top = quarter % 2 == 0 ? 0 : 8;

        for (unsigned row = 0; row < 8; ++row) {
            for (unsigned dot = 0; dot < 8; ++dot) {
                const uint8_t byte = read(context, at + quarter * 32u + row * 4u + dot / 2u);
                const unsigned color = dot % 2 == 0 ? byte >> 4 : byte & 15u;

                out[(top + row) * V2_FACTS_ICON + left + dot] = color != 0 ? palette[color] : 0;
                any = any || color != 0;
            }
        }
    }
    return any;
}

/* An icon of the status bar: 8 bytes a row, the high nibble first; opaque. */
static void read_icon(v2_facts_read read, void *context, unsigned icon, const uint32_t palette[16],
                      uint32_t *out)
{
    const uint32_t at = ICONS + (uint32_t)icon * ICON_SIZE;

    for (unsigned row = 0; row < V2_FACTS_ICON; ++row) {
        for (unsigned dot = 0; dot < V2_FACTS_ICON; ++dot) {
            const uint8_t byte = read(context, at + row * 8u + dot / 2u);
            const unsigned color = dot % 2 == 0 ? byte >> 4 : byte & 15u;

            out[row * V2_FACTS_ICON + dot] = palette[color != 0 ? color : ICON_BACK];
        }
    }
}

bool v2_facts_read_pictures(v2_facts *f, v2_facts_read read, void *context)
{
    uint32_t gem_palette[16];
    uint32_t icon_palette[16];
    uint32_t item_palette[16];
    uint32_t red[V2_FACTS_ICON * V2_FACTS_ICON];
    uint32_t blue[V2_FACTS_ICON * V2_FACTS_ICON];

    for (unsigned i = 0; i < 16; ++i) {
        gem_palette[i] =
            grb_color(read16(read, context, SPRITE_PALETTES + GEM_PALETTE * 32u + 2u * i));
        icon_palette[i] = grb_color(read16(read, context, ICON_PALETTE + 2u * i));
        item_palette[i] =
            grb_color(read16(read, context, SPRITE_PALETTES + ITEM_PALETTE * 32u + 2u * i));
    }
    if (!read_pattern(read, context, PCG + GEM_RED_PATTERN * PATTERN_SIZE, gem_palette, red) ||
        !read_pattern(read, context, PCG + GEM_BLUE_PATTERN * PATTERN_SIZE, gem_palette, blue)) {
        return false;
    }
    for (unsigned n = 0; n < V2_FACTS_ITEMS; ++n) {
        const uint32_t frame = (ITEM_HEALTH_TYPE + n - ITEM_FIRST_TYPE) * ITEM_FRAME_COUNT;

        read_pattern(read, context, ITEM_FRAMES + frame * PATTERN_SIZE, item_palette,
                     f->item_pictures[n]);
    }
    memcpy(f->gem_red, red, sizeof red);
    memcpy(f->gem_blue, blue, sizeof blue);
    for (unsigned n = 0; n < V2_FACTS_WEAPONS; ++n) {
        read_icon(read, context, n, icon_palette, f->weapon_icons[n]);
    }
    for (unsigned n = 0; n < V2_FACTS_MAGICS; ++n) {
        read_icon(read, context, MAGIC_ICONS + n, icon_palette, f->magic_icons[n]);
    }
    f->pictures = true;
    return true;
}

bool v2_facts_take_bar(v2_facts *f, const uint32_t *picture, int width, int height, int pitch)
{
    unsigned brightest = 0;

    if (picture == NULL || width <= 0 || height <= 0 || pitch < width) {
        return false;
    }
    /* The game's screen is 256 x 256 dots, drawn at the picture's size. */
    for (int y = 0; y < V2_FACTS_BAR_HEIGHT; ++y) {
        const int sy = (V2_FACTS_BAR_TOP + y) * height / 256;

        for (int x = 0; x < V2_FACTS_BAR_WIDTH; ++x) {
            const int sx = x * width / V2_FACTS_BAR_WIDTH;
            const uint32_t p = picture[(size_t)sy * (size_t)pitch + (size_t)sx];
            const unsigned r = (p >> 16) & 0xFFu;
            const unsigned g = (p >> 8) & 0xFFu;
            const unsigned b = p & 0xFFu;
            const unsigned most = r > g ? (r > b ? r : b) : (g > b ? g : b);

            if (most > brightest) {
                brightest = most;
            }
        }
    }
    if (brightest < BAR_BRIGHT) {
        return false;
    }
    for (int y = 0; y < V2_FACTS_BAR_HEIGHT; ++y) {
        const int sy = (V2_FACTS_BAR_TOP + y) * height / 256;

        for (int x = 0; x < V2_FACTS_BAR_WIDTH; ++x) {
            const int sx = x * width / V2_FACTS_BAR_WIDTH;

            f->bar_picture[(size_t)y * V2_FACTS_BAR_WIDTH + (size_t)x] =
                UINT32_C(0xFF000000) | picture[(size_t)sy * (size_t)pitch + (size_t)sx];
        }
    }
    f->bar = true;
    return true;
}

v2_facts_place v2_facts_bar_place(v2_facts_part part)
{
    /*
     * The status bar's routines draw the weapon's level at (80, 214) after
     * the "L" of the bar's picture, the weapon's icon at (88, 214), the
     * magic's at (152, 214), the counter's two digits at (168, 214), 16 lines
     * each; the gauges' segments, 8 dots apart from x = 32, at lines 241 and
     * 248, 7 lines each, after their names.
     */
    static const v2_facts_place places[V2_FACTS_PARTS] = {
        [V2_FACTS_PART_WEAPON] = {71, 21, 34, 18},
        [V2_FACTS_PART_MAGIC] = {151, 21, 17, 18},
        [V2_FACTS_PART_COUNTER] = {168, 21, 17, 18},
        [V2_FACTS_PART_GAUGES] = {0, 48, 256, 16},
    };
    const v2_facts_place none = {0, 0, 0, 0};

    return (unsigned)part < V2_FACTS_PARTS ? places[part] : none;
}
