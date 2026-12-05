/*
 * What the program's tutorial shows of a game under way: Yuko's counters and
 * equipment, and pictures the game itself draws (the gems, the icons of the
 * weapons and magics, the status bar).
 *
 * They are read by the program, never by the game: through a function that
 * reads the emulated machine's memory without any access of its own (no time
 * passes, nothing changes), so that a game reads the same with or without
 * the tutorial.
 *
 * Yuko's state is the main program's (VAL1): it means something once a game
 * has reached its action. The gems' pictures are those of the sprite
 * patterns of the action (the same in every act); the icons are the status
 * bar's, kept in the main program's memory; the items' pictures are the first
 * frames of their animations, kept in text VRAM during the action; the status
 * bar is taken from the picture of a frame of the action, unless it is too
 * dark (a fade).
 */
#ifndef V2_VALIS2_FACTS_H
#define V2_VALIS2_FACTS_H

#include <stdbool.h>
#include <stdint.h>

enum {
    V2_FACTS_WEAPONS = 5, /* Bullet, Laser, Cluster, Exploder, Hunter: 1 to 5 */
    V2_FACTS_SUITS = 8,   /* Pajamas, Sailor, Blazer, Valis, Offense, Defense, Reiko, Hyper: 0-7 */
    V2_FACTS_MAGICS = 4,  /* Diff, Integral, Evade, Crash: 1 to 4 */
    V2_FACTS_ITEMS = 4,   /* the health, the high jump, the end of the scene, Valia's: 1 to 4 */
    V2_FACTS_ICON = 16,   /* an icon, a gem or an item: 16 x 16 dots */
    V2_FACTS_BAR_WIDTH = 256, /* the status bar: the lowest 64 lines of the action's picture */
    V2_FACTS_BAR_HEIGHT = 64,
    V2_FACTS_BAR_TOP = 192 /* its first line in a picture of 256 lines */
};

/* The parts of the status bar the tutorial points at. */
typedef enum v2_facts_part {
    V2_FACTS_PART_WEAPON,  /* the weapon held: its level ("L" and a digit) and its icon */
    V2_FACTS_PART_MAGIC,   /* the icon of the magic chosen */
    V2_FACTS_PART_COUNTER, /* the counter of the gems */
    V2_FACTS_PART_GAUGES,  /* Yuko's health (YUUKO) and an enemy's (ENEMY) */
    V2_FACTS_PARTS
} v2_facts_part;

/* A place in the status bar, in the game's dots from its top left corner. */
typedef struct v2_facts_place {
    int x;
    int y;
    int width;
    int height;
} v2_facts_place;

typedef struct v2_facts {
    bool known; /* Yuko's state read (a game that reached its action) */
    unsigned stage;
    unsigned gems; /* the counter of the status bar, 99 at most */
    unsigned health;
    unsigned health_max;
    unsigned armour;                    /* the percentage the equipment screen shows (0: none) */
    unsigned weapon;                    /* the weapon held, 1-5 (0: none) */
    unsigned weapon_level;              /* its level, 1-4 */
    unsigned suit;                      /* the suit worn, 0-7 */
    unsigned magic;                     /* the magic chosen, 1-4 (0: none) */
    bool weapons[V2_FACTS_WEAPONS + 1]; /* found, by number (0 unused) */
    bool suits[V2_FACTS_SUITS];
    bool magics[V2_FACTS_MAGICS + 1];
    bool guard; /* the item that keeps the cursed suit from holding Yuko was found */

    /* The pictures, 0xAARRGGBB (alpha 0: see-through). */
    bool pictures;                                    /* the gems, the icons, the items read */
    uint32_t gem_red[V2_FACTS_ICON * V2_FACTS_ICON];  /* worth one */
    uint32_t gem_blue[V2_FACTS_ICON * V2_FACTS_ICON]; /* worth ten */
    uint32_t weapon_icons[V2_FACTS_WEAPONS][V2_FACTS_ICON * V2_FACTS_ICON];
    uint32_t magic_icons[V2_FACTS_MAGICS][V2_FACTS_ICON * V2_FACTS_ICON];
    uint32_t item_pictures[V2_FACTS_ITEMS][V2_FACTS_ICON * V2_FACTS_ICON];
    bool bar; /* the status bar taken */
    uint32_t bar_picture[V2_FACTS_BAR_WIDTH * V2_FACTS_BAR_HEIGHT];
} v2_facts;

/* A byte of the emulated machine's memory, at any address, read without an access. */
typedef uint8_t (*v2_facts_read)(void *context, uint32_t address);

/* Nothing known: a game starting. */
void v2_facts_clear(v2_facts *f);

/* Yuko's counters and equipment (to read once the game has reached its action). */
void v2_facts_read_state(v2_facts *f, v2_facts_read read, void *context);

/*
 * The gems, the icons and the items, during the action; false (the pictures
 * kept as they were) when the gems' patterns are not where the action keeps
 * them.
 */
bool v2_facts_read_pictures(v2_facts *f, v2_facts_read read, void *context);

/*
 * The status bar taken from the picture of a frame of the action (0x00RRGGBB
 * or 0xFFRRGGBB, pitch in pixels, the game's screen of 256 x 256 dots at any
 * size); false (the bar kept as it was) when the picture is too dark to
 * show it: a fade.
 */
bool v2_facts_take_bar(v2_facts *f, const uint32_t *picture, int width, int height, int pitch);

/* Where a part of the status bar is. */
v2_facts_place v2_facts_bar_place(v2_facts_part part);

#endif
