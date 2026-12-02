/*
 * File system helpers.
 *
 * Every path is UTF-8. On Windows the paths are converted to UTF-16 and the
 * wide-character API is used, so that non-ASCII paths work whatever the
 * system code page. Both '/' and '\\' are accepted as separators on Windows.
 *
 * Functions that fail return false (or NULL) and leave a description of the
 * cause in errno, readable with strerror().
 */
#ifndef V2_BASE_FS_H
#define V2_BASE_FS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

enum { V2_PATH_CAPACITY = 1024 };

FILE *v2_fs_open(const char *path, const char *mode);

/* Reads a whole file into a malloc'ed buffer. Files larger than max_size fail (EFBIG). */
bool v2_fs_read_file(const char *path, size_t max_size, uint8_t **data, size_t *size);
/* Creates or truncates a file and writes data to it. */
bool v2_fs_write_file(const char *path, const void *data, size_t size);

bool v2_fs_is_dir(const char *path);
bool v2_fs_is_file(const char *path);
/* Creates a directory and any missing parent. Succeeds if it already exists. */
bool v2_fs_make_dirs(const char *path);
/* Deletes a file, or an empty directory. */
bool v2_fs_remove_file(const char *path);
bool v2_fs_remove_dir(const char *path);
/* Renames a file, replacing the file of the new name if there is one. */
bool v2_fs_rename(const char *from, const char *to);

/* Calls visit for every entry of a directory except "." and "..", in no particular order. */
typedef bool (*v2_fs_dir_visitor)(void *context, const char *name, bool is_dir);
bool v2_fs_list_dir(const char *path, v2_fs_dir_visitor visit, void *context);

/* Directory of the running executable, with a trailing separator. */
bool v2_fs_executable_dir(char *out, size_t capacity);
/* Absolute form of a path that may not exist yet. */
bool v2_fs_absolute(const char *path, char *out, size_t capacity);

/* Joins two path parts with '/', unless dir is empty or already ends with a separator. */
bool v2_path_join(char *out, size_t capacity, const char *dir, const char *name);
/* Part after the last separator. */
const char *v2_path_file_name(const char *path);
/* Part before the last separator, without it; "" when there is none. */
bool v2_path_parent(char *out, size_t capacity, const char *path);
bool v2_path_is_separator(char c);

#if defined(_WIN32)
#include <wchar.h>
/* Converts a NUL-terminated UTF-16 string to a malloc'ed UTF-8 string. */
char *v2_fs_utf8_from_wide(const wchar_t *text);
/* Converts a NUL-terminated UTF-8 string to a malloc'ed UTF-16 string. */
wchar_t *v2_fs_wide_from_utf8(const char *text);
#endif

#endif
