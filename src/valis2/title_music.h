/*
 * The music of the game's title screen, played once behind the program's
 * start menu.
 *
 * The title screen ends the opening: GLANG's script shows the game's name
 * while its sound driver (sound_glang.c) plays the song 43.0B of disk 1,
 * looped for as long as the screen lasts (MSTART(43,1)). Asked without its
 * loop (MSTART(43,0)), the driver plays each track's order list once, its
 * introduction included, then stops the track: the song is heard once to its
 * end, about 88 seconds.
 *
 * The program plays it with the game itself: a machine booted as for a game,
 * whose opening runs another script than the disk's (lang/scripts.h): the
 * driver started with its sample bank, the song asked for without its loop,
 * then nothing but waiting, on a black screen, with no key read. The script
 * needs the rewritten routines running, which take the opening's script from
 * memory.
 */
#ifndef V2_VALIS2_TITLE_MUSIC_H
#define V2_VALIS2_TITLE_MUSIC_H

#include <stdbool.h>
#include <stdint.h>

/* The song of the title screen: its number for the opening's driver (the file 43.0B). */
#define V2_TITLE_MUSIC_SONG 43

/* The opening's script that plays it once and waits (the text of a language file). */
extern const char v2_title_music_script[];

/*
 * The song has been played to its end: the driver started it and every
 * track has ended. Read by the program in GLANG's memory (no access of the
 * machine, no time); false before the song started, or without the memory.
 */
bool v2_title_music_ended(const uint8_t *ram, uint32_t ram_size);

#endif
