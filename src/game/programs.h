/*
 * The game's 68000 programs: where each one is stored and how to read it.
 *
 * HUMAN.SYS, the operating system, is not listed: its services are
 * reimplemented instead of run.
 */
#ifndef V2_GAME_PROGRAMS_H
#define V2_GAME_PROGRAMS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "disk/disk_set.h"

typedef struct game_program {
    const char *name;
    unsigned disk;
    const char *path; /* on its disk */
    /*
     * Relocatable .X programs: address they are placed at for the analysis,
     * where the game never puts anything (main RAM above 8 MB, absent from the
     * machines it targets). Their own addresses then never collide with the
     * absolute addresses they use (vectors, I/O, the other programs), as they
     * would at their link address 0. Unused for absolute programs.
     */
    uint32_t analysis_base;
} game_program;

/* The programs, in boot order. */
size_t game_program_count(void);
const game_program *game_program_at(size_t index);
/* Program by name, ignoring case, or NULL. */
const game_program *game_program_find(const char *name);

/* True when the program is stored as a packed .A68 file. */
bool game_program_packed(const game_program *p);

/*
 * Reads the program file from the disk set: the file itself, or its unpacked
 * contents for a .A68 file (a .Z program). The data is malloc'ed. On failure,
 * error receives the cause.
 */
bool game_program_read(const game_program *p, const v2_disk_set *set, uint8_t **data, size_t *size,
                       char *error, size_t error_capacity);

#endif
