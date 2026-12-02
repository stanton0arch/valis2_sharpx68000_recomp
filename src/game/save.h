/*
 * The game's save: the boot sector of disk B (1024 bytes), written by the game
 * itself from its state in memory, the signature "ｳﾞｧﾘｽ2" first. "Continue",
 * in the window of a new game, reads it back only when the signature is
 * there; without it, the game starts from its beginning.
 *
 * A dump of disk B may carry the save of a game once played on that disk.
 * Every game started from such an image would find it: left out (in memory,
 * the image file is never modified), a game finds only the saves it made.
 */
#ifndef V2_GAME_SAVE_H
#define V2_GAME_SAVE_H

#include <stdbool.h>
#include <stdint.h>

#include "disk/disk_set.h"

enum {
    GAME_SAVE_DISK = 2,           /* disk B */
    GAME_SAVE_SIZE = 1024,        /* its boot sector */
    GAME_SAVE_SIGNATURE_SIZE = 6, /* "ｳﾞｧﾘｽ2" in Shift-JIS half-width */
    GAME_SAVE_STAGE_OFFSET = 0x18 /* the scene the save starts at (a big-endian word) */
};

/* True when the bytes start with the save's signature. */
bool game_save_signed(const uint8_t *sector);

/*
 * Clears the boot sector of disk B in memory when it carries a save. True when
 * one was there; *stage (if not NULL) then receives its scene.
 */
bool game_save_clear(v2_disk_set *set, unsigned *stage);

#endif
