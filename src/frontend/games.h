/*
 * The games of the program: each game started from the menu ("New game") is
 * kept in a directory of its own under the games' root (save/games/0001,
 * 0002...; a number is never given twice), which holds:
 *  - game.txt: its settings, chosen as it was made (the gameplay, which may
 *    change over the game; the language and the opening, which do not; its
 *    cheats), and what the menu shows of it (when it was made and last left,
 *    how long it was played, the scene of the action it was left in);
 *  - the sectors the game writes (its own saves, apart from the other games');
 *  - state.dat: the state of the game it is taken up again from (the
 *    program's own file, see frontend/main.c), none before the action;
 *  - thumbnail.bmp: the picture of the game as it was left (that of its
 *    state when it has one);
 *  - its savestates, when it was made with them (frontend/savestates.h).
 *
 * Nothing here knows of the host or of the machine: the program hands over
 * the picture and the facts.
 */
#ifndef V2_FRONTEND_GAMES_H
#define V2_FRONTEND_GAMES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "frontend/settings.h"

enum {
    V2_GAME_ACTS = 6,
    V2_GAME_STAGES = 21,
    V2_THUMBNAIL_WIDTH = 256, /* the picture as the window shows it (4:3), a quarter of 1024 */
    V2_THUMBNAIL_HEIGHT = 192
};

#define V2_GAMES_DIR_NAME "games"
#define V2_GAME_FILE_NAME "game.txt"
#define V2_THUMBNAIL_FILE_NAME "thumbnail.bmp"
#define V2_STATE_FILE_NAME "state.dat" /* the state of the game it was left in (the program's) */

typedef struct v2_game {
    unsigned number; /* its directory (0: a game not kept) */
    /* Its settings. */
    bool enhanced_gameplay;          /* Yuko's enhanced jumps, else the game's own */
    char language[V2_SETTINGS_CODE]; /* of the texts and subtitles */
    bool skip_opening;
    bool savestates;     /* its savestates: chosen as it is made, a page over it */
    bool cheats;         /* the cheats of the game: chosen as it is made, a page over it */
    unsigned start_act;  /* 1 to V2_GAME_ACTS: the act it starts at (with the cheats) */
    bool full_equipment; /* every weapon, suit and magic at the start (with the cheats) */
    /* What the menu shows of it. */
    int64_t created;       /* seconds since 1970 (UTC) */
    int64_t left;          /* when it was last left, 0 never */
    uint64_t play_seconds; /* how long it was played, the program's menu not counted */
    unsigned stage;        /* the scene of the action it was left in (1 to 21), 0 none yet */
} v2_game;

/*
 * A game of the default settings: enhanced, the default language, the
 * opening, no savestates, no cheats.
 */
void v2_game_default(v2_game *g);

/* game.txt: what it lacks or cannot use keeps its default (the number is the directory's). */
size_t v2_game_format(const v2_game *g, char *out, size_t capacity);
void v2_game_parse(v2_game *g, const char *text, size_t size);

/* The stage an act begins at (1 to V2_GAME_ACTS; 1 otherwise). */
unsigned v2_game_act_stage(unsigned act);
/* The act of a stage (1 to V2_GAME_STAGES) and its place in the act, from 1; false for none. */
bool v2_game_stage_act(unsigned stage, unsigned *act, unsigned *scene);

/* A game's directory under the root. */
bool v2_game_dir(const char *root, unsigned number, char *out, size_t capacity);

/*
 * A new game: its directory made under the root (made too) with the next
 * number, and its game.txt written; g->number is set, and g->created when it
 * is 0. False (and errno) when it cannot be made.
 */
bool v2_game_create(const char *root, v2_game *g);
/* Its game.txt written again (through a file of its own, renamed: never half written). */
bool v2_game_write(const char *root, const v2_game *g);
bool v2_game_read(const char *root, unsigned number, v2_game *g);
/* The game deleted: its directory and all its files. */
bool v2_game_delete(const char *root, unsigned number);

/*
 * The games of the root, the one left last first (then the newest): a
 * malloc'ed array of *count (free it; NULL when there is none).
 */
v2_game *v2_games_list(const char *root, size_t *count);

/* When it was last left, or made when never left: the order of the list. */
int64_t v2_game_last_time(const v2_game *g);

/* "2026-12-02 21:14", in the host's time zone. */
void v2_game_format_date(int64_t seconds, char *out, size_t capacity);
/* "1 h 12 min", "5 min", "less than a minute". */
void v2_game_format_duration(uint64_t seconds, char *out, size_t capacity);

/*
 * A thumbnail (V2_THUMBNAIL_WIDTH x V2_THUMBNAIL_HEIGHT, 0x00RRGGBB) made from
 * a picture of the game (width x height, pitch pixels a row), each of its
 * dots the average of those it covers: the picture as the window shows it.
 */
void v2_thumbnail_from_picture(const uint32_t *picture, int width, int height, int pitch,
                               uint32_t *thumbnail);
/* Its file, in the game's directory (thumbnail.bmp). */
bool v2_thumbnail_write(const char *root, unsigned number, const uint32_t *thumbnail);
bool v2_thumbnail_read(const char *root, unsigned number, uint32_t *thumbnail);
/* A thumbnail's file at a path (written through a file of its own, renamed). */
bool v2_thumbnail_write_file(const char *path, const uint32_t *thumbnail);
bool v2_thumbnail_read_file(const char *path, uint32_t *thumbnail);

#endif
