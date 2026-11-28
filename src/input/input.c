/*
 * Player input: joystick port byte, recording and replay.
 */
#include "input/input.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"

uint8_t v2_joy_port_byte(bool up, bool down, bool left, bool right, int stick_x, int stick_y,
                         bool trigger_a, bool trigger_b)
{
    uint8_t bits = 0;

    if (up || stick_y <= -V2_JOY_AXIS_THRESHOLD) {
        bits |= V2_JOY_UP;
    }
    if (down || stick_y >= V2_JOY_AXIS_THRESHOLD) {
        bits |= V2_JOY_DOWN;
    }
    if (left || stick_x <= -V2_JOY_AXIS_THRESHOLD) {
        bits |= V2_JOY_LEFT;
    }
    if (right || stick_x >= V2_JOY_AXIS_THRESHOLD) {
        bits |= V2_JOY_RIGHT;
    }
    if ((bits & (V2_JOY_UP | V2_JOY_DOWN)) == (V2_JOY_UP | V2_JOY_DOWN)) {
        bits &= (uint8_t)~(V2_JOY_UP | V2_JOY_DOWN);
    }
    if ((bits & (V2_JOY_LEFT | V2_JOY_RIGHT)) == (V2_JOY_LEFT | V2_JOY_RIGHT)) {
        bits &= (uint8_t)~(V2_JOY_LEFT | V2_JOY_RIGHT);
    }
    if (trigger_a) {
        bits |= V2_JOY_A;
    }
    if (trigger_b) {
        bits |= V2_JOY_B;
    }
    return (uint8_t)~bits;
}

/* ---------------------------------------------------------------------------------------------
 * Recording
 */

void v2_input_log_init(v2_input_log *log)
{
    memset(log, 0, sizeof *log);
}

void v2_input_log_free(v2_input_log *log)
{
    free(log->events);
    memset(log, 0, sizeof *log);
}

void v2_input_log_option(v2_input_log *log, const char *name, const char *value)
{
    v2_input_option *o;

    for (size_t i = 0; i < log->option_count; ++i) {
        if (strcmp(log->options[i].name, name) == 0) {
            snprintf(log->options[i].value, sizeof log->options[i].value, "%s", value);
            return;
        }
    }
    if (log->option_count == sizeof log->options / sizeof log->options[0]) {
        return;
    }
    o = &log->options[log->option_count++];
    snprintf(o->name, sizeof o->name, "%s", name);
    snprintf(o->value, sizeof o->value, "%s", value);
}

const char *v2_input_log_get_option(const v2_input_log *log, const char *name)
{
    for (size_t i = 0; i < log->option_count; ++i) {
        if (strcmp(log->options[i].name, name) == 0) {
            return log->options[i].value;
        }
    }
    return NULL;
}

size_t v2_input_log_checkpoints(const v2_input_log *log)
{
    size_t count = 0;

    for (size_t i = 0; i < log->count; ++i) {
        count += log->events[i].kind == V2_INPUT_CHECK;
    }
    return count;
}

bool v2_input_log_add(v2_input_log *log, uint64_t frame, v2_input_kind kind, unsigned code,
                      uint32_t value)
{
    v2_input_event *e;

    if (log->count == log->capacity) {
        const size_t capacity = log->capacity != 0 ? log->capacity * 2 : 256;
        v2_input_event *grown = realloc(log->events, capacity * sizeof *grown);

        if (grown == NULL) {
            return false;
        }
        log->events = grown;
        log->capacity = capacity;
    }
    e = &log->events[log->count++];
    e->frame = frame;
    e->kind = (uint8_t)kind;
    e->code = (uint8_t)code;
    e->value = value;
    return true;
}

bool v2_input_log_save(const v2_input_log *log, const char *path, const char *header)
{
    FILE *f = v2_fs_open(path, "wb");
    bool ok;

    if (f == NULL) {
        return false;
    }
    fprintf(f, "# %s\n", header);
    for (size_t i = 0; i < log->option_count; ++i) {
        fprintf(f, "option %s %s\n", log->options[i].name, log->options[i].value);
    }
    for (size_t i = 0; i < log->count; ++i) {
        const v2_input_event *e = &log->events[i];

        switch (e->kind) {
        case V2_INPUT_KEY:
            fprintf(f, "%llu key %02X %u\n", (unsigned long long)e->frame, e->code,
                    (unsigned)e->value);
            break;
        case V2_INPUT_JOY:
            fprintf(f, "%llu joy %u %02X\n", (unsigned long long)e->frame, e->code + 1u,
                    (unsigned)e->value);
            break;
        case V2_INPUT_CHECK:
            fprintf(f, "%llu check %08X\n", (unsigned long long)e->frame, (unsigned)e->value);
            break;
        default:
            fprintf(f, "%llu end\n", (unsigned long long)e->frame);
            break;
        }
    }
    ok = ferror(f) == 0;
    ok = fclose(f) == 0 && ok;
    return ok;
}

static bool parse_line(v2_input_log *log, char *line, uint64_t *last_frame, char *why,
                       size_t capacity)
{
    char *p = line;
    char *end = NULL;
    unsigned long long frame;
    unsigned long a;
    unsigned long b;

    while (*p == ' ' || *p == '\t') {
        ++p;
    }
    if (*p == '\0' || *p == '#') {
        return true;
    }
    if (strncmp(p, "option ", 7) == 0) {
        char *name = p + 7;
        char *value = strchr(name, ' ');

        if (value == NULL) {
            snprintf(why, capacity, "option without a value");
            return false;
        }
        *value++ = '\0';
        v2_input_log_option(log, name, value);
        return true;
    }
    frame = strtoull(p, &end, 10);
    if (end == p || *end != ' ') {
        snprintf(why, capacity, "frame number expected");
        return false;
    }
    if (frame < *last_frame) {
        snprintf(why, capacity, "frames out of order");
        return false;
    }
    *last_frame = frame;
    p = end + 1;
    if (strncmp(p, "end", 3) == 0 && (p[3] == '\0' || isspace((unsigned char)p[3]))) {
        return v2_input_log_add(log, frame, V2_INPUT_END, 0, 0);
    }
    if (strncmp(p, "key ", 4) == 0) {
        a = strtoul(p + 4, &end, 16);
        if (end == p + 4 || a == 0 || a > 0x7F) {
            snprintf(why, capacity, "invalid key code");
            return false;
        }
        p = end;
        b = strtoul(p, &end, 10);
        if (end == p || b > 1) {
            snprintf(why, capacity, "key state 1 or 0 expected");
            return false;
        }
        return v2_input_log_add(log, frame, V2_INPUT_KEY, (unsigned)a, (unsigned)b);
    }
    if (strncmp(p, "joy ", 4) == 0) {
        a = strtoul(p + 4, &end, 10);
        if (end == p + 4 || a < 1 || a > 2) {
            snprintf(why, capacity, "joystick port 1 or 2 expected");
            return false;
        }
        p = end;
        b = strtoul(p, &end, 16);
        if (end == p || b > 0xFF) {
            snprintf(why, capacity, "invalid joystick byte");
            return false;
        }
        return v2_input_log_add(log, frame, V2_INPUT_JOY, (unsigned)a - 1u, (unsigned)b);
    }
    if (strncmp(p, "check ", 6) == 0) {
        a = strtoul(p + 6, &end, 16);
        if (end == p + 6 || end - (p + 6) > 8) {
            snprintf(why, capacity, "invalid state hash");
            return false;
        }
        return v2_input_log_add(log, frame, V2_INPUT_CHECK, 0, (uint32_t)a);
    }
    snprintf(why, capacity, "unknown event");
    return false;
}

bool v2_input_log_parse(v2_input_log *log, const char *text, char *error, size_t capacity)
{
    const char *p = text;
    unsigned line_number = 0;
    uint64_t last_frame = 0;

    v2_input_log_free(log);
    while (*p != '\0') {
        char line[256];
        size_t length = 0;
        char why[96];

        ++line_number;
        while (*p != '\0' && *p != '\n') {
            if (*p != '\r' && length + 1 < sizeof line) {
                line[length++] = *p;
            }
            ++p;
        }
        if (*p == '\n') {
            ++p;
        }
        line[length] = '\0';
        why[0] = '\0';
        if (!parse_line(log, line, &last_frame, why, sizeof why)) {
            snprintf(error, capacity, "line %u: %s", line_number, why[0] ? why : "out of memory");
            v2_input_log_free(log);
            return false;
        }
    }
    return true;
}

bool v2_input_log_load(v2_input_log *log, const char *path, char *error, size_t capacity)
{
    uint8_t *data = NULL;
    size_t size = 0;
    char *text;
    bool ok;

    v2_input_log_free(log);
    if (!v2_fs_read_file(path, 64u * 1024u * 1024u, &data, &size)) {
        snprintf(error, capacity, "cannot read the file");
        return false;
    }
    text = malloc(size + 1);
    if (text == NULL) {
        free(data);
        snprintf(error, capacity, "not enough memory");
        return false;
    }
    memcpy(text, data, size);
    text[size] = '\0';
    free(data);
    ok = v2_input_log_parse(log, text, error, capacity);
    free(text);
    return ok;
}

const v2_input_event *v2_input_log_next(v2_input_log *log, uint64_t frame)
{
    if (log->next < log->count && log->events[log->next].frame <= frame) {
        return &log->events[log->next++];
    }
    return NULL;
}
