/*
 * The music of the title screen played once (title_music.h).
 */
#include "valis2/title_music.h"

#include <stddef.h>

#define STRING(x) #x
#define NUMBER(x) STRING(x)

/*
 * TOKUSHU(8) starts the driver and reads the samples of its ADPCM track (the
 * opening's own start of its sound); MSTART's second argument 0 plays the
 * song without its loop; the loop that follows only waits, for good: the
 * end of the script would end GLANG, and the program after it would silence
 * the sound chips.
 */
#define START_ONCE "MSTART(" NUMBER(V2_TITLE_MUSIC_SONG) ",0)\n"
#define WAIT_FOR_GOOD "A=0\nWHILE A<1\nWAIT(30000)\nENDWHILE\nEND\n"

const char v2_title_music_script[] = "TOKUSHU(8)\n" START_ONCE WAIT_FOR_GOOD;

/* The opening's sound driver (sound_glang.c; GLANG is not relocatable). */
enum {
    G_MUSIC_PLAYING = 0x042CEC, /* word: the number of the music last started */
    G_MUSIC_ON = 0x042CEE,      /* word: $FF once a music was started */
    G_TRACKS = 0x0B583E,        /* the tracks' records */
    TRACK_SIZE = 0x30,          /* each first holds a long: where its order list goes on, */
    TRACK_COUNT = 9             /* its three high bytes clear once the track has ended */
};

static unsigned word_at(const uint8_t *ram, uint32_t address)
{
    return (unsigned)ram[address] << 8 | ram[address + 1u];
}

bool v2_title_music_ended(const uint8_t *ram, uint32_t ram_size)
{
    if (ram == NULL || ram_size < (uint32_t)G_TRACKS + TRACK_COUNT * TRACK_SIZE) {
        return false;
    }
    if (word_at(ram, G_MUSIC_ON) == 0 || word_at(ram, G_MUSIC_PLAYING) != V2_TITLE_MUSIC_SONG) {
        return false;
    }
    for (uint32_t track = G_TRACKS; track < (uint32_t)G_TRACKS + TRACK_COUNT * TRACK_SIZE;
         track += TRACK_SIZE) {
        if ((ram[track] | ram[track + 1u] | ram[track + 2u]) != 0) {
            return false;
        }
    }
    return true;
}
