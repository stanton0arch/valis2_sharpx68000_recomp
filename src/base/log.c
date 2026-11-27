/*
 * Leveled logger.
 *
 * Each line is formatted into a local buffer and handed to every sink with a
 * single fwrite() call. C runtimes lock a stream for the duration of such a
 * call, so lines written from different threads never interleave. The file is
 * flushed after every line so that the log stays complete after a crash.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* localtime_r */
#endif

#include "base/log.h"

#include <stdio.h>

#include "base/fs.h"
#include <string.h>
#include <time.h>

enum { LOG_LINE_CAPACITY = 2048, LOG_PATH_CAPACITY = 1024 };

static struct {
    FILE *file;
    char path[LOG_PATH_CAPACITY];
    v2_log_level level;
    bool to_stderr;
    bool clock_started;
    struct timespec start;
} g_log = {NULL, {0}, V2_LOG_INFO, true, false, {0, 0}};

static const char *const k_level_names[] = {"TRACE", "DEBUG", "INFO", "WARN", "ERROR", "OFF"};
_Static_assert(V2_ARRAY_COUNT(k_level_names) == V2_LOG_OFF + 1, "level name table out of sync");

static void start_clock(void)
{
    if (!g_log.clock_started) {
        g_log.clock_started = timespec_get(&g_log.start, TIME_UTC) == TIME_UTC;
    }
}

static double elapsed_seconds(void)
{
    struct timespec now;

    if (!g_log.clock_started || timespec_get(&now, TIME_UTC) != TIME_UTC) {
        return 0.0;
    }
    return (double)(now.tv_sec - g_log.start.tv_sec) +
           (double)(now.tv_nsec - g_log.start.tv_nsec) * 1e-9;
}

static bool local_time(const time_t *when, struct tm *out)
{
#if defined(_WIN32)
    return localtime_s(out, when) == 0;
#else
    return localtime_r(when, out) != NULL;
#endif
}

static int ascii_lower(int c)
{
    return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
}

static bool equals_ignore_case(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        if (ascii_lower((unsigned char)*a) != ascii_lower((unsigned char)*b)) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == *b;
}

/* Number of characters snprintf() actually stored in a buffer of `room` bytes. */
static size_t stored_length(int result, size_t room)
{
    if (result < 0 || room == 0) {
        return 0;
    }
    return ((size_t)result < room) ? (size_t)result : room - 1;
}

bool v2_log_open(const char *path)
{
    time_t now;
    struct tm local;
    char stamp[32] = "unknown";

    v2_log_close();
    start_clock();
    if (path == NULL || path[0] == '\0') {
        return false;
    }
    g_log.file = v2_fs_open(path, "w"); /* UTF-8 path on every platform */
    if (g_log.file == NULL) {
        return false;
    }
    snprintf(g_log.path, sizeof g_log.path, "%s", path);

    now = time(NULL);
    if (local_time(&now, &local)) {
        strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &local);
    }
    V2_LOGI("log", "session started %s (local time)", stamp);
    return true;
}

void v2_log_close(void)
{
    if (g_log.file != NULL) {
        fclose(g_log.file);
        g_log.file = NULL;
    }
    g_log.path[0] = '\0';
}

const char *v2_log_file_path(void)
{
    return (g_log.file != NULL) ? g_log.path : NULL;
}

void v2_log_set_level(v2_log_level level)
{
    g_log.level = level;
}

v2_log_level v2_log_get_level(void)
{
    return g_log.level;
}

bool v2_log_enabled(v2_log_level level)
{
    return level < V2_LOG_OFF && level >= g_log.level;
}

void v2_log_set_stderr(bool enabled)
{
    g_log.to_stderr = enabled;
}

const char *v2_log_level_name(v2_log_level level)
{
    return ((unsigned)level <= V2_LOG_OFF) ? k_level_names[level] : "?";
}

bool v2_log_parse_level(const char *text, v2_log_level *level)
{
    static const char *const names[] = {"trace", "debug", "info", "warn", "error", "off"};

    if (text == NULL) {
        return false;
    }
    for (size_t i = 0; i < V2_ARRAY_COUNT(names); ++i) {
        if (equals_ignore_case(text, names[i])) {
            *level = (v2_log_level)i;
            return true;
        }
    }
    return false;
}

void v2_log_write(v2_log_level level, const char *tag, const char *format, ...)
{
    va_list args;

    va_start(args, format);
    v2_log_vwrite(level, tag, format, args);
    va_end(args);
}

void v2_log_vwrite(v2_log_level level, const char *tag, const char *format, va_list args)
{
    char line[LOG_LINE_CAPACITY];
    const size_t room = sizeof line - 1; /* one byte kept for the final newline */
    size_t length;

    if (!v2_log_enabled(level)) {
        return;
    }
    start_clock();

    length = stored_length(snprintf(line, room, "[%10.3f] %-5s %s: ", elapsed_seconds(),
                                    k_level_names[level], (tag != NULL) ? tag : "-"),
                           room);
    length += stored_length(vsnprintf(line + length, room - length, format, args), room - length);

    /* Messages carry no trailing newline; drop any so that every line ends once. */
    while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r')) {
        --length;
    }
    line[length++] = '\n';
    line[length] = '\0';

    if (g_log.file != NULL) {
        fwrite(line, 1, length, g_log.file);
        fflush(g_log.file);
    }
    if (g_log.to_stderr) {
        fwrite(line, 1, length, stderr);
    }
}
