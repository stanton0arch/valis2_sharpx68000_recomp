/*
 * Player input, independent of the host: the joystick port byte, and the
 * recording and replay of a session's inputs.
 *
 * The joystick port byte is active low: bit 0 up, 1 down, 2 left, 3 right,
 * 5 trigger A, 6 trigger B; bits 4 and 7 always read 1.
 *
 * Inputs only change between two frames, and the emulation is deterministic,
 * so the list of input changes with their frame numbers reproduces a session
 * exactly (with the same options and disk images). A recording is a text
 * file:
 *
 *   # comment lines (the first one names the program and its version)
 *   option NAME VALUE     settings that change the course of the game
 *   F key CODE 1|0        X68000 key CODE (hexadecimal) pressed or released
 *                         before frame F + 1 runs
 *   F joy PORT BITS       joystick port 1 or 2 now reads BITS (hexadecimal)
 *   F check HASH          hash of the machine state once frame F has run
 *                         (hexadecimal), checked on replay
 *   F end                 last frame of the session
 *
 * The checkpoints turn a recording into a regression test: a replay that
 * follows the recorded session meets the same hashes, and the first one that
 * differs tells from which frame the emulation went another way.
 */
#ifndef V2_INPUT_INPUT_H
#define V2_INPUT_INPUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    V2_JOY_UP = 0x01,
    V2_JOY_DOWN = 0x02,
    V2_JOY_LEFT = 0x04,
    V2_JOY_RIGHT = 0x08,
    V2_JOY_A = 0x20,
    V2_JOY_B = 0x40,
    V2_JOY_IDLE = 0xFF, /* port byte with nothing pressed */
    V2_JOY_AXIS_THRESHOLD = 16384
};

/*
 * Port byte (active low) of a pad: D-pad directions, an analogue stick
 * (-32768..32767 per axis, past half way counts as a direction) and the two
 * triggers. Opposite directions cancel each other.
 */
uint8_t v2_joy_port_byte(bool up, bool down, bool left, bool right, int stick_x, int stick_y,
                         bool trigger_a, bool trigger_b);

typedef enum v2_input_kind {
    V2_INPUT_KEY,
    V2_INPUT_JOY,
    V2_INPUT_CHECK,
    V2_INPUT_END
} v2_input_kind;

typedef struct v2_input_event {
    uint64_t frame;
    uint32_t value; /* 1 pressed / 0 released, the port byte, or the state hash */
    uint8_t kind;   /* v2_input_kind */
    uint8_t code;   /* key scan code, or joystick port (0 or 1) */
} v2_input_event;

typedef struct v2_input_option {
    char name[32];
    char value[96];
} v2_input_option;

typedef struct v2_input_log {
    v2_input_event *events;
    size_t count;
    size_t capacity;
    size_t next; /* replay position */
    v2_input_option options[12];
    size_t option_count;
} v2_input_log;

void v2_input_log_init(v2_input_log *log);
void v2_input_log_free(v2_input_log *log);

/* Records a setting (at most 8 are kept). */
void v2_input_log_option(v2_input_log *log, const char *name, const char *value);
/* The value of a recorded setting, or NULL. */
const char *v2_input_log_get_option(const v2_input_log *log, const char *name);

/* Appends an event; events must come in frame order. False when out of memory. */
bool v2_input_log_add(v2_input_log *log, uint64_t frame, v2_input_kind kind, unsigned code,
                      uint32_t value);

/* Number of checkpoints in the recording. */
size_t v2_input_log_checkpoints(const v2_input_log *log);

/* Writes the recording; header is the first comment line. */
bool v2_input_log_save(const v2_input_log *log, const char *path, const char *header);

/*
 * Reads a recording. On failure, error explains (with the line number) and the
 * log is left empty.
 */
bool v2_input_log_load(v2_input_log *log, const char *path, char *error, size_t capacity);
/* Same from text in memory (NUL-terminated). */
bool v2_input_log_parse(v2_input_log *log, const char *text, char *error, size_t capacity);

/*
 * Replay: the next event due at `frame` (whose frame is at most `frame`), or
 * NULL when none is due. Events are returned once each, in order.
 */
const v2_input_event *v2_input_log_next(v2_input_log *log, uint64_t frame);

#endif
