/*
 * File system helpers: UTF-8 paths on every platform.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* readlink, getcwd */
#endif

#include "base/fs.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#endif

/* Upper bound accepted for max_size, so that max_size + 1 never overflows. */
#define READ_LIMIT ((size_t)-1 / 2)

bool v2_path_is_separator(char c)
{
#if defined(_WIN32)
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

#if defined(_WIN32)

static void set_errno_from_win32(DWORD error)
{
    switch (error) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_INVALID_DRIVE:
        errno = ENOENT;
        break;
    case ERROR_ACCESS_DENIED:
    case ERROR_SHARING_VIOLATION:
        errno = EACCES;
        break;
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS:
        errno = EEXIST;
        break;
    case ERROR_NOT_ENOUGH_MEMORY:
    case ERROR_OUTOFMEMORY:
        errno = ENOMEM;
        break;
    case ERROR_FILENAME_EXCED_RANGE:
        errno = ENAMETOOLONG;
        break;
    case ERROR_INVALID_NAME:
        errno = EINVAL;
        break;
    default:
        errno = EIO;
        break;
    }
}

#define widen v2_fs_wide_from_utf8

wchar_t *v2_fs_wide_from_utf8(const char *text)
{
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    wchar_t *wide;

    if (count <= 0) {
        errno = EINVAL;
        return NULL;
    }
    wide = malloc((size_t)count * sizeof *wide);
    if (wide == NULL) {
        errno = ENOMEM;
        return NULL;
    }
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, count) != count) {
        free(wide);
        errno = EINVAL;
        return NULL;
    }
    return wide;
}

char *v2_fs_utf8_from_wide(const wchar_t *text)
{
    const int count = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    char *utf8;

    if (count <= 0) {
        errno = EINVAL;
        return NULL;
    }
    utf8 = malloc((size_t)count);
    if (utf8 == NULL) {
        errno = ENOMEM;
        return NULL;
    }
    if (WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, count, NULL, NULL) != count) {
        free(utf8);
        errno = EINVAL;
        return NULL;
    }
    return utf8;
}

FILE *v2_fs_open(const char *path, const char *mode)
{
    wchar_t *wide_path = widen(path);
    wchar_t *wide_mode = (wide_path != NULL) ? widen(mode) : NULL;
    FILE *file = NULL;

    if (wide_path != NULL && wide_mode != NULL) {
        file = _wfopen(wide_path, wide_mode);
    }
    free(wide_path);
    free(wide_mode);
    return file;
}

static DWORD file_attributes(const char *path)
{
    wchar_t *wide = widen(path);
    DWORD attributes;

    if (wide == NULL) {
        return INVALID_FILE_ATTRIBUTES;
    }
    attributes = GetFileAttributesW(wide);
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        set_errno_from_win32(GetLastError());
    }
    free(wide);
    return attributes;
}

bool v2_fs_is_dir(const char *path)
{
    const DWORD attributes = file_attributes(path);

    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool v2_fs_is_file(const char *path)
{
    const DWORD attributes = file_attributes(path);

    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static bool make_one_dir(const char *path)
{
    wchar_t *wide = widen(path);
    bool ok;

    if (wide == NULL) {
        return false;
    }
    ok = CreateDirectoryW(wide, NULL) != 0;
    if (!ok) {
        const DWORD error = GetLastError();

        ok = error == ERROR_ALREADY_EXISTS && v2_fs_is_dir(path);
        if (!ok) {
            set_errno_from_win32(error);
        }
    }
    free(wide);
    return ok;
}

bool v2_fs_remove_file(const char *path)
{
    wchar_t *wide = widen(path);
    bool ok;

    if (wide == NULL) {
        return false;
    }
    ok = DeleteFileW(wide) != 0;
    if (!ok) {
        set_errno_from_win32(GetLastError());
    }
    free(wide);
    return ok;
}

bool v2_fs_remove_dir(const char *path)
{
    wchar_t *wide = widen(path);
    bool ok;

    if (wide == NULL) {
        return false;
    }
    ok = RemoveDirectoryW(wide) != 0;
    if (!ok) {
        set_errno_from_win32(GetLastError());
    }
    free(wide);
    return ok;
}

bool v2_fs_rename(const char *from, const char *to)
{
    wchar_t *wide_from = widen(from);
    wchar_t *wide_to = wide_from != NULL ? widen(to) : NULL;
    bool ok = false;

    if (wide_from != NULL && wide_to != NULL) {
        ok = MoveFileExW(wide_from, wide_to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
        if (!ok) {
            set_errno_from_win32(GetLastError());
        }
    }
    free(wide_from);
    free(wide_to);
    return ok;
}

bool v2_fs_list_dir(const char *path, v2_fs_dir_visitor visit, void *context)
{
    wchar_t *wide = widen(path);
    wchar_t *pattern;
    size_t length;
    WIN32_FIND_DATAW found;
    HANDLE handle;
    bool ok = true;

    if (wide == NULL) {
        return false;
    }
    length = wcslen(wide);
    pattern = malloc((length + 3) * sizeof *pattern);
    if (pattern == NULL) {
        free(wide);
        errno = ENOMEM;
        return false;
    }
    memcpy(pattern, wide, length * sizeof *pattern);
    if (length > 0 && pattern[length - 1] != L'\\' && pattern[length - 1] != L'/') {
        pattern[length++] = L'\\';
    }
    pattern[length++] = L'*';
    pattern[length] = L'\0';
    free(wide);

    handle = FindFirstFileW(pattern, &found);
    free(pattern);
    if (handle == INVALID_HANDLE_VALUE) {
        set_errno_from_win32(GetLastError());
        return false;
    }
    do {
        char *name;

        if (wcscmp(found.cFileName, L".") == 0 || wcscmp(found.cFileName, L"..") == 0) {
            continue;
        }
        name = v2_fs_utf8_from_wide(found.cFileName);
        if (name == NULL) {
            continue; /* not representable; cannot happen with valid UTF-16 */
        }
        ok = visit(context, name, (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
        free(name);
    } while (ok && FindNextFileW(handle, &found));
    FindClose(handle);
    return true;
}

bool v2_fs_executable_dir(char *out, size_t capacity)
{
    DWORD room = 260;
    wchar_t *wide = NULL;
    char *utf8;
    char *cut;

    for (;;) {
        wchar_t *bigger = realloc(wide, room * sizeof *wide);
        DWORD length;

        if (bigger == NULL) {
            free(wide);
            errno = ENOMEM;
            return false;
        }
        wide = bigger;
        length = GetModuleFileNameW(NULL, wide, room);
        if (length == 0) {
            set_errno_from_win32(GetLastError());
            free(wide);
            return false;
        }
        if (length < room) {
            break;
        }
        room *= 2;
    }
    utf8 = v2_fs_utf8_from_wide(wide);
    free(wide);
    if (utf8 == NULL) {
        return false;
    }
    cut = utf8 + strlen(utf8);
    while (cut > utf8 && !v2_path_is_separator(cut[-1])) {
        --cut;
    }
    *cut = '\0';
    if ((size_t)(cut - utf8) + 1 > capacity) {
        free(utf8);
        errno = ENAMETOOLONG;
        return false;
    }
    memcpy(out, utf8, (size_t)(cut - utf8) + 1);
    free(utf8);
    return true;
}

bool v2_fs_absolute(const char *path, char *out, size_t capacity)
{
    wchar_t *wide = widen(path);
    wchar_t *full;
    DWORD length;
    char *utf8;
    size_t size;

    if (wide == NULL) {
        return false;
    }
    length = GetFullPathNameW(wide, 0, NULL, NULL);
    if (length == 0) {
        set_errno_from_win32(GetLastError());
        free(wide);
        return false;
    }
    full = malloc((size_t)length * sizeof *full);
    if (full == NULL) {
        free(wide);
        errno = ENOMEM;
        return false;
    }
    if (GetFullPathNameW(wide, length, full, NULL) == 0) {
        set_errno_from_win32(GetLastError());
        free(full);
        free(wide);
        return false;
    }
    free(wide);
    utf8 = v2_fs_utf8_from_wide(full);
    free(full);
    if (utf8 == NULL) {
        return false;
    }
    size = strlen(utf8) + 1;
    if (size > capacity) {
        free(utf8);
        errno = ENAMETOOLONG;
        return false;
    }
    memcpy(out, utf8, size);
    free(utf8);
    return true;
}

#else /* POSIX */

FILE *v2_fs_open(const char *path, const char *mode)
{
    return fopen(path, mode);
}

bool v2_fs_is_dir(const char *path)
{
    struct stat info;

    return stat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

bool v2_fs_is_file(const char *path)
{
    struct stat info;

    return stat(path, &info) == 0 && S_ISREG(info.st_mode);
}

static bool make_one_dir(const char *path)
{
    if (mkdir(path, 0777) == 0) {
        return true;
    }
    if (errno == EEXIST && v2_fs_is_dir(path)) {
        return true;
    }
    return false;
}

bool v2_fs_remove_file(const char *path)
{
    return unlink(path) == 0;
}

bool v2_fs_remove_dir(const char *path)
{
    return rmdir(path) == 0;
}

bool v2_fs_rename(const char *from, const char *to)
{
    return rename(from, to) == 0;
}

bool v2_fs_list_dir(const char *path, v2_fs_dir_visitor visit, void *context)
{
    DIR *dir = opendir(path);
    struct dirent *entry;
    bool ok = true;

    if (dir == NULL) {
        return false;
    }
    while (ok && (entry = readdir(dir)) != NULL) {
        char full[V2_PATH_CAPACITY];

        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        if (!v2_path_join(full, sizeof full, path, entry->d_name)) {
            continue;
        }
        ok = visit(context, entry->d_name, v2_fs_is_dir(full));
    }
    closedir(dir);
    return true;
}

bool v2_fs_executable_dir(char *out, size_t capacity)
{
#if defined(__APPLE__) || defined(__linux__)
    char path[V2_PATH_CAPACITY];
    size_t length;
#if defined(__APPLE__)
    uint32_t size = (uint32_t)sizeof path;

    if (_NSGetExecutablePath(path, &size) != 0) {
        errno = ENAMETOOLONG;
        return false;
    }
    length = strlen(path);
#else
    const ssize_t count = readlink("/proc/self/exe", path, sizeof path - 1);

    if (count <= 0) {
        return false;
    }
    length = (size_t)count;
    path[length] = '\0';
#endif
    while (length > 0 && path[length - 1] != '/') {
        --length;
    }
    if (length + 1 > capacity) {
        errno = ENAMETOOLONG;
        return false;
    }
    memcpy(out, path, length);
    out[length] = '\0';
    return true;
#else
    (void)out;
    (void)capacity;
    errno = ENOSYS;
    return false;
#endif
}

bool v2_fs_absolute(const char *path, char *out, size_t capacity)
{
    char cwd[V2_PATH_CAPACITY];

    if (path[0] == '/') {
        if (strlen(path) + 1 > capacity) {
            errno = ENAMETOOLONG;
            return false;
        }
        memcpy(out, path, strlen(path) + 1);
        return true;
    }
    if (getcwd(cwd, sizeof cwd) == NULL) {
        return false;
    }
    if (!v2_path_join(out, capacity, cwd, path)) {
        errno = ENAMETOOLONG;
        return false;
    }
    return true;
}

#endif /* POSIX */

bool v2_fs_read_file(const char *path, size_t max_size, uint8_t **data, size_t *size)
{
    FILE *file;
    uint8_t *buffer = NULL;
    size_t capacity = 0;
    size_t length = 0;

    *data = NULL;
    *size = 0;
    if (max_size > READ_LIMIT) {
        max_size = READ_LIMIT;
    }
    file = v2_fs_open(path, "rb");
    if (file == NULL) {
        return false;
    }
    for (;;) {
        size_t got;

        if (length == capacity) {
            size_t grown;
            uint8_t *bigger;

            if (capacity > max_size) {
                errno = EFBIG;
                goto fail;
            }
            grown = (capacity == 0) ? (size_t)64 * 1024 : capacity * 2;
            if (grown > max_size + 1) {
                grown = max_size + 1;
            }
            bigger = realloc(buffer, grown);
            if (bigger == NULL) {
                errno = ENOMEM;
                goto fail;
            }
            buffer = bigger;
            capacity = grown;
        }
        got = fread(buffer + length, 1, capacity - length, file);
        length += got;
        if (got == 0) {
            if (ferror(file)) {
                errno = EIO;
                goto fail;
            }
            break;
        }
    }
    fclose(file);
    if (length > max_size) {
        free(buffer);
        errno = EFBIG;
        return false;
    }
    *data = buffer;
    *size = length;
    return true;

fail:
    fclose(file);
    free(buffer);
    return false;
}

bool v2_fs_write_file(const char *path, const void *data, size_t size)
{
    FILE *file = v2_fs_open(path, "wb");
    bool ok;

    if (file == NULL) {
        return false;
    }
    ok = fwrite(data, 1, size, file) == size;
    if (fclose(file) != 0) {
        ok = false;
    }
    if (!ok && errno == 0) {
        errno = EIO;
    }
    return ok;
}

/* Index of the first character after the root of an absolute path. */
static size_t root_length(const char *path)
{
#if defined(_WIN32)
    if (v2_path_is_separator(path[0]) && v2_path_is_separator(path[1])) {
        /* UNC path: \\server\share\ is the root. */
        size_t i = 2;
        int parts = 0;

        while (path[i] != '\0' && parts < 2) {
            if (v2_path_is_separator(path[i])) {
                ++parts;
            }
            ++i;
        }
        return i;
    }
    if (path[0] != '\0' && path[1] == ':') {
        return v2_path_is_separator(path[2]) ? 3 : 2;
    }
#endif
    return v2_path_is_separator(path[0]) ? 1 : 0;
}

bool v2_fs_make_dirs(const char *path)
{
    char buffer[V2_PATH_CAPACITY];
    size_t length = strlen(path);
    size_t start;

    if (length == 0) {
        errno = EINVAL;
        return false;
    }
    if (length >= sizeof buffer) {
        errno = ENAMETOOLONG;
        return false;
    }
    memcpy(buffer, path, length + 1);
    while (length > 1 && v2_path_is_separator(buffer[length - 1])) {
        buffer[--length] = '\0';
    }
    if (v2_fs_is_dir(buffer)) {
        return true;
    }
    start = root_length(buffer);
    for (size_t i = start; i < length; ++i) {
        if (v2_path_is_separator(buffer[i]) && i > start && !v2_path_is_separator(buffer[i - 1])) {
            const char saved = buffer[i];

            buffer[i] = '\0';
            if (!make_one_dir(buffer)) {
                return false;
            }
            buffer[i] = saved;
        }
    }
    return make_one_dir(buffer);
}

bool v2_path_join(char *out, size_t capacity, const char *dir, const char *name)
{
    const size_t dir_length = strlen(dir);
    const size_t name_length = strlen(name);
    const bool separator = dir_length > 0 && !v2_path_is_separator(dir[dir_length - 1]);
    const size_t total = dir_length + (separator ? 1 : 0) + name_length;
    char *p;

    if (total + 1 > capacity) {
        if (capacity > 0) {
            out[0] = '\0';
        }
        return false;
    }
    /* memmove: out may alias dir. */
    memmove(out, dir, dir_length);
    p = out + dir_length;
    if (separator) {
        *p++ = '/';
    }
    memmove(p, name, name_length);
    p[name_length] = '\0';
    return true;
}

const char *v2_path_file_name(const char *path)
{
    const char *name = path;

    for (const char *p = path; *p != '\0'; ++p) {
        if (v2_path_is_separator(*p)) {
            name = p + 1;
        }
    }
    return name;
}

bool v2_path_parent(char *out, size_t capacity, const char *path)
{
    const char *name = v2_path_file_name(path);
    const size_t root = root_length(path);
    size_t length = (size_t)(name - path);

    /* Drop the separators before the name, but keep a root such as "/" or "C:/". */
    while (length > root && v2_path_is_separator(path[length - 1])) {
        --length;
    }
    if (length + 1 > capacity) {
        return false;
    }
    memmove(out, path, length);
    out[length] = '\0';
    return true;
}
