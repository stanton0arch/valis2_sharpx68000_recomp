/*
 * Tests of the player input library: joystick port byte, recordings.
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "input/input.h"
#include "test.h"

static void test_joystick_byte(void)
{
    CHECK(v2_joy_port_byte(false, false, false, false, 0, 0, false, false) == V2_JOY_IDLE);
    /* Active low: a pressed direction clears its bit; bits 4 and 7 stay set. */
    CHECK(v2_joy_port_byte(true, false, false, false, 0, 0, false, false) == 0xFE);
    CHECK(v2_joy_port_byte(false, false, false, true, 0, 0, true, false) == 0xD7);
    CHECK(v2_joy_port_byte(false, false, false, false, 0, 0, false, true) == 0xBF);
    /* The stick counts past half way; opposite directions cancel each other. */
    CHECK(v2_joy_port_byte(false, false, false, false, -20000, 0, false, false) == 0xFB);
    CHECK(v2_joy_port_byte(false, false, false, false, 10000, 32767, false, false) == 0xFD);
    CHECK(v2_joy_port_byte(true, true, false, false, 0, 0, false, false) == V2_JOY_IDLE);
    CHECK(v2_joy_port_byte(false, false, true, false, 32767, 0, false, false) == V2_JOY_IDLE);
}

static void test_recording(void)
{
    static const char text[] = "# test recording\r\n"
                               "option patch none\n"
                               "option fast-disk 1\n"
                               "\n"
                               "10 key 1D 1\n"
                               "16 key 1D 0\n"
                               "16 joy 1 F7\n"
                               "40 joy 2 DF\n"
                               "50 end\n";
    v2_input_log log;
    v2_input_log again;
    char error[128];
    const v2_input_event *e;
    char path[] = "test_input_recording.txt";

    v2_input_log_init(&log);
    v2_input_log_init(&again);
    CHECK(v2_input_log_parse(&log, text, error, sizeof error));
    CHECK(log.count == 5);
    CHECK(strcmp(v2_input_log_get_option(&log, "patch"), "none") == 0);
    CHECK(strcmp(v2_input_log_get_option(&log, "fast-disk"), "1") == 0);
    CHECK(v2_input_log_get_option(&log, "ram") == NULL);

    /* Replay: events come once each, when their frame is reached. */
    CHECK(v2_input_log_next(&log, 9) == NULL);
    e = v2_input_log_next(&log, 10);
    CHECK(e != NULL && e->kind == V2_INPUT_KEY && e->code == 0x1D && e->value == 1);
    CHECK(v2_input_log_next(&log, 10) == NULL);
    e = v2_input_log_next(&log, 16);
    CHECK(e != NULL && e->kind == V2_INPUT_KEY && e->value == 0);
    e = v2_input_log_next(&log, 16);
    CHECK(e != NULL && e->kind == V2_INPUT_JOY && e->code == 0 && e->value == 0xF7);
    e = v2_input_log_next(&log, 100);
    CHECK(e != NULL && e->kind == V2_INPUT_JOY && e->code == 1 && e->value == 0xDF);
    e = v2_input_log_next(&log, 100);
    CHECK(e != NULL && e->kind == V2_INPUT_END && e->frame == 50);
    CHECK(v2_input_log_next(&log, 100) == NULL);

    /* Saving then loading gives the same events and options. */
    CHECK(v2_input_log_save(&log, path, "test"));
    CHECK(v2_input_log_load(&again, path, error, sizeof error));
    CHECK(again.count == log.count);
    for (size_t i = 0; i < log.count && i < again.count; ++i) {
        CHECK(again.events[i].frame == log.events[i].frame &&
              again.events[i].kind == log.events[i].kind &&
              again.events[i].code == log.events[i].code &&
              again.events[i].value == log.events[i].value);
    }
    CHECK(strcmp(v2_input_log_get_option(&again, "fast-disk"), "1") == 0);
    remove(path);

    /* Malformed recordings are refused with the line number. */
    CHECK(!v2_input_log_parse(&again, "5 key 1D 1\n3 key 1D 0\n", error, sizeof error));
    CHECK(strncmp(error, "line 2", 6) == 0 && again.count == 0);
    CHECK(!v2_input_log_parse(&again, "5 key 80 1\n", error, sizeof error));
    CHECK(!v2_input_log_parse(&again, "5 joy 3 FF\n", error, sizeof error));
    CHECK(!v2_input_log_parse(&again, "5 press 1D\n", error, sizeof error));
    CHECK(!v2_input_log_parse(&again, "key 1D 1\n", error, sizeof error));

    v2_input_log_free(&log);
    v2_input_log_free(&again);
}

static void test_checkpoints(void)
{
    static const char text[] = "option stage 4\n"
                               "0 check 0A1B2C3D\n"
                               "0 key 1D 1\n"
                               "64 check FFFFFFFF\n"
                               "70 end\n";
    v2_input_log log;
    v2_input_log again;
    char error[128];
    const v2_input_event *e;
    char path[] = "test_input_checkpoints.txt";

    v2_input_log_init(&log);
    v2_input_log_init(&again);
    CHECK(v2_input_log_parse(&log, text, error, sizeof error));
    CHECK(log.count == 4);
    CHECK(v2_input_log_checkpoints(&log) == 2);
    CHECK(strcmp(v2_input_log_get_option(&log, "stage"), "4") == 0);

    /* A checkpoint comes before the inputs of its frame, with its full 32-bit hash. */
    e = v2_input_log_next(&log, 0);
    CHECK(e != NULL && e->kind == V2_INPUT_CHECK && e->value == 0x0A1B2C3Du);
    e = v2_input_log_next(&log, 0);
    CHECK(e != NULL && e->kind == V2_INPUT_KEY);
    e = v2_input_log_next(&log, 64);
    CHECK(e != NULL && e->kind == V2_INPUT_CHECK && e->value == 0xFFFFFFFFu && e->frame == 64);

    /* Saved and read back unchanged. */
    CHECK(v2_input_log_save(&log, path, "test"));
    CHECK(v2_input_log_load(&again, path, error, sizeof error));
    CHECK(again.count == log.count && v2_input_log_checkpoints(&again) == 2);
    for (size_t i = 0; i < log.count && i < again.count; ++i) {
        CHECK(again.events[i].kind == log.events[i].kind &&
              again.events[i].value == log.events[i].value);
    }
    remove(path);

    /* A hash longer than 32 bits, or none, is refused. */
    CHECK(!v2_input_log_parse(&again, "0 check 123456789\n", error, sizeof error));
    CHECK(!v2_input_log_parse(&again, "0 check\n", error, sizeof error));

    v2_input_log_free(&log);
    v2_input_log_free(&again);
}

void test_input(void)
{
    test_joystick_byte();
    test_recording();
    test_checkpoints();
}
