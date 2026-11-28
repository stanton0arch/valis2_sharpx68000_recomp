/*
 * Addresses of the game's code the system software may watch (the CPU calls
 * it before the instruction there runs): where programs are entered, and the
 * start-up code whose inputs the start options provide. The recompiler makes
 * the native code call the watcher at these addresses too.
 */
#ifndef V2_HLE_HLE_WATCH_H
#define V2_HLE_HLE_WATCH_H

enum {
    /* VBOOT calls the .Z header of GLANG, whose first word branches on. */
    V2_WATCH_GLANG_HEADER = 0x03FFE4,
    /* VAL1 calls the overlays at the start of their text. */
    V2_WATCH_OVERLAY_TEXT = 0x008000,
    /* VAL1: sub_0801A2, entered once the command line is read; then after its key tests. */
    V2_WATCH_VAL1_KEY_TESTS = 0x0801A2,
    V2_WATCH_VAL1_KEYS_READ = 0x0801AE,
    /* GLANG: sub_040240, which reads the inputs deciding on the opening; then its RTS. */
    V2_WATCH_GLANG_KEY_TESTS = 0x040240,
    V2_WATCH_GLANG_KEYS_READ = 0x04028E
};

#define V2_HLE_WATCHED_ADDRESSES                                                                 \
    {                                                                                            \
        V2_WATCH_GLANG_HEADER, V2_WATCH_OVERLAY_TEXT, V2_WATCH_VAL1_KEY_TESTS,                   \
            V2_WATCH_VAL1_KEYS_READ, V2_WATCH_GLANG_KEY_TESTS, V2_WATCH_GLANG_KEYS_READ          \
    }

#endif
