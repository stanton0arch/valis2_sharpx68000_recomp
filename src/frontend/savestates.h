/*
 * The savestates of a game, when it was made with them (its choice in "New
 * game"): V2_SAVESTATE_SLOTS slots, numbered from 1 and kept in place, each
 * holding a state of the game made during the action (the program's own
 * state file, see frontend/main.c), in the game's directory beside its other
 * files (frontend/games.h):
 *  - savestateN.dat: the state;
 *  - savestateN.bmp: the picture of the game then (a thumbnail);
 *  - savestateN.txt: when it was made, the scene, how long the game had been
 *    played, the program that made it and the format of its state.
 * A slot holds a savestate when its state file is there; deleting the game
 * deletes them with it.
 *
 * Nothing here knows of the host or of the machine: the program writes the
 * state and its picture, then the words of it (v2_savestate_write_info).
 */
#ifndef V2_FRONTEND_SAVESTATES_H
#define V2_FRONTEND_SAVESTATES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    V2_SAVESTATE_SLOTS = 5,
    V2_SAVESTATE_VERSION = 32 /* the program's version and its terminator */
};

typedef enum v2_savestate_file {
    V2_SAVESTATE_STATE,   /* savestateN.dat */
    V2_SAVESTATE_PICTURE, /* savestateN.bmp */
    V2_SAVESTATE_INFO     /* savestateN.txt */
} v2_savestate_file;

typedef struct v2_savestate {
    bool used;                          /* the slot holds one (its state file is there) */
    int64_t made;                       /* seconds since 1970 (UTC); 0: unknown */
    unsigned stage;                     /* the scene of the action (1 to 21); 0: unknown */
    uint64_t play_seconds;              /* how long the game had been played then */
    char version[V2_SAVESTATE_VERSION]; /* the program that made it ("": unknown) */
    unsigned format;                    /* the format of its state; 0: unknown */
} v2_savestate;

/* The path of a file of a slot (1 to V2_SAVESTATE_SLOTS) in a game's directory. */
bool v2_savestate_path(const char *dir, unsigned slot, v2_savestate_file file, char *out,
                       size_t capacity);

/* Its words as text (lines of `key = "value"`); returns their length (truncated to capacity - 1).
 */
size_t v2_savestate_format(const v2_savestate *s, char *out, size_t capacity);
/* Reads them: what the text lacks or cannot use is left as it was (s->used is not touched). */
void v2_savestate_parse(v2_savestate *s, const char *text, size_t size);

/* Its words written (through a file of their own, renamed): after its state and picture. */
bool v2_savestate_write_info(const char *dir, unsigned slot, const v2_savestate *s);

/*
 * The slots of a game's directory: slots[i] for slot i + 1. With thumbnails
 * (V2_SAVESTATE_SLOTS pictures of V2_THUMBNAIL_WIDTH x V2_THUMBNAIL_HEIGHT, or
 * NULL), each slot's picture read; pictured[i] tells which were (may be NULL).
 */
void v2_savestates_read(const char *dir, v2_savestate slots[V2_SAVESTATE_SLOTS],
                        uint32_t *thumbnails, bool pictured[V2_SAVESTATE_SLOTS]);

/* How many slots of a game's directory hold a savestate. */
unsigned v2_savestates_count(const char *dir);

/* A slot emptied: its files deleted (those already missing count as deleted). */
bool v2_savestate_delete(const char *dir, unsigned slot);

#endif
