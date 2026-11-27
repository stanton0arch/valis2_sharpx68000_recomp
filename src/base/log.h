/*
 * Leveled logger with two sinks: an optional log file and standard error.
 *
 * Every message becomes one line:
 *
 *     [     1.234] INFO  video: window 1024x768
 *
 * The time stamp counts seconds since the logger was first used.
 */
#ifndef V2_BASE_LOG_H
#define V2_BASE_LOG_H

#include <stdarg.h>
#include <stdbool.h>

#include "base/compiler.h"

typedef enum v2_log_level {
    V2_LOG_TRACE = 0,
    V2_LOG_DEBUG,
    V2_LOG_INFO,
    V2_LOG_WARN,
    V2_LOG_ERROR,
    V2_LOG_OFF
} v2_log_level;

/* Opens the log file, truncating it. Standard error keeps working if this fails. */
bool v2_log_open(const char *path);
void v2_log_close(void);
/* Path of the open log file, or NULL when no file is open. */
const char *v2_log_file_path(void);

/* Messages below this level are discarded. Set it before starting other threads. */
void v2_log_set_level(v2_log_level level);
v2_log_level v2_log_get_level(void);
bool v2_log_enabled(v2_log_level level);
void v2_log_set_stderr(bool enabled);

const char *v2_log_level_name(v2_log_level level);
/* Parses "trace", "debug", "info", "warn", "error" or "off" (any case). */
bool v2_log_parse_level(const char *text, v2_log_level *level);

void v2_log_write(v2_log_level level, const char *tag, const char *format, ...)
    V2_PRINTF_LIKE(3, 4);
void v2_log_vwrite(v2_log_level level, const char *tag, const char *format, va_list args)
    V2_PRINTF_LIKE(3, 0);

/* The arguments are only evaluated when the level is enabled. */
#define V2_LOG_AT(level, tag, ...)                                                                 \
    do {                                                                                           \
        if (v2_log_enabled(level)) {                                                               \
            v2_log_write((level), (tag), __VA_ARGS__);                                             \
        }                                                                                          \
    } while (0)

#define V2_LOGT(tag, ...) V2_LOG_AT(V2_LOG_TRACE, tag, __VA_ARGS__)
#define V2_LOGD(tag, ...) V2_LOG_AT(V2_LOG_DEBUG, tag, __VA_ARGS__)
#define V2_LOGI(tag, ...) V2_LOG_AT(V2_LOG_INFO, tag, __VA_ARGS__)
#define V2_LOGW(tag, ...) V2_LOG_AT(V2_LOG_WARN, tag, __VA_ARGS__)
#define V2_LOGE(tag, ...) V2_LOG_AT(V2_LOG_ERROR, tag, __VA_ARGS__)

#endif
