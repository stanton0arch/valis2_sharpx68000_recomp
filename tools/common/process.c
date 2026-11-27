/*
 * Running another program and waiting for it.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* fork, execvp, waitpid */
#endif

#include "common/process.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"

#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

/* Appends one argument, quoted the way the Microsoft C runtime splits command lines. */
static bool append_argument(char **line, size_t *length, size_t *capacity, const char *arg)
{
    const bool quote = arg[0] == '\0' || strpbrk(arg, " \t\"") != NULL;
    const size_t worst = strlen(arg) * 2 + 4;

    if (*length + worst + 1 > *capacity) {
        const size_t wanted = (*length + worst + 1) * 2;
        char *grown = realloc(*line, wanted);

        if (grown == NULL) {
            return false;
        }
        *line = grown;
        *capacity = wanted;
    }
    if (*length > 0) {
        (*line)[(*length)++] = ' ';
    }
    if (!quote) {
        memcpy(*line + *length, arg, strlen(arg));
        *length += strlen(arg);
        (*line)[*length] = '\0';
        return true;
    }
    (*line)[(*length)++] = '"';
    for (const char *p = arg;; ++p) {
        size_t backslashes = 0;

        while (*p == '\\') {
            ++backslashes;
            ++p;
        }
        if (*p == '\0') {
            /* Backslashes before the closing quote are doubled. */
            for (size_t i = 0; i < backslashes * 2; ++i) {
                (*line)[(*length)++] = '\\';
            }
            break;
        }
        if (*p == '"') {
            for (size_t i = 0; i < backslashes * 2 + 1; ++i) {
                (*line)[(*length)++] = '\\';
            }
        } else {
            for (size_t i = 0; i < backslashes; ++i) {
                (*line)[(*length)++] = '\\';
            }
        }
        (*line)[(*length)++] = *p;
    }
    (*line)[(*length)++] = '"';
    (*line)[*length] = '\0';
    return true;
}

/* System message of the last error, in English when the system has it, as UTF-8. */
static void win32_error(char *error, size_t capacity, const char *what)
{
    const DWORD code = GetLastError();
    const DWORD flags = FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    wchar_t wide[256] = L"";
    char *text;

    if (FormatMessageW(flags, NULL, code, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), wide,
                       (DWORD)(sizeof wide / sizeof wide[0]), NULL) == 0) {
        FormatMessageW(flags, NULL, code, 0, wide, (DWORD)(sizeof wide / sizeof wide[0]), NULL);
    }
    text = v2_fs_utf8_from_wide(wide);
    if (text != NULL) {
        for (size_t n = strlen(text); n > 0 && (text[n - 1] == '\n' || text[n - 1] == '\r' ||
                                                text[n - 1] == ' ' || text[n - 1] == '.');
             --n) {
            text[n - 1] = '\0';
        }
    }
    snprintf(error, capacity, "%s: %s (error %lu)", what, text != NULL ? text : "system error",
             (unsigned long)code);
    free(text);
}

bool tool_run_process(const char *const *argv, const char *output_path, int *exit_code,
                      char *error, size_t error_capacity)
{
    SECURITY_ATTRIBUTES inherit = {sizeof inherit, NULL, TRUE};
    STARTUPINFOW startup;
    PROCESS_INFORMATION process;
    char *line = NULL;
    size_t length = 0;
    size_t capacity = 0;
    wchar_t *wide_line = NULL;
    wchar_t *wide_program = NULL;
    wchar_t *wide_output = NULL;
    HANDLE output = INVALID_HANDLE_VALUE;
    HANDLE input = INVALID_HANDLE_VALUE;
    DWORD code = 0;
    bool ok = false;

    for (size_t i = 0; argv[i] != NULL; ++i) {
        if (!append_argument(&line, &length, &capacity, argv[i])) {
            snprintf(error, error_capacity, "out of memory");
            free(line);
            return false;
        }
    }
    wide_line = line != NULL ? v2_fs_wide_from_utf8(line) : NULL;
    wide_output = v2_fs_wide_from_utf8(output_path);
    if (strpbrk(argv[0], "/\\:") != NULL) {
        wide_program = v2_fs_wide_from_utf8(argv[0]);
    }
    if (wide_line == NULL || wide_output == NULL ||
        (strpbrk(argv[0], "/\\:") != NULL && wide_program == NULL)) {
        snprintf(error, error_capacity, "invalid command line or path");
        goto done;
    }
    output = CreateFileW(wide_output, GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, NULL);
    if (output == INVALID_HANDLE_VALUE) {
        win32_error(error, error_capacity, output_path);
        goto done;
    }
    input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    memset(&startup, 0, sizeof startup);
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = input;
    startup.hStdOutput = output;
    startup.hStdError = output;
    if (!CreateProcessW(wide_program, wide_line, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL,
                        &startup, &process)) {
        win32_error(error, error_capacity, argv[0]);
        goto done;
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    if (!GetExitCodeProcess(process.hProcess, &code)) {
        code = (DWORD)-1;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    *exit_code = (int)code;
    ok = true;

done:
    if (output != INVALID_HANDLE_VALUE) {
        CloseHandle(output);
    }
    if (input != INVALID_HANDLE_VALUE) {
        CloseHandle(input);
    }
    free(line);
    free(wide_line);
    free(wide_program);
    free(wide_output);
    return ok;
}

#else

#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

bool tool_run_process(const char *const *argv, const char *output_path, int *exit_code,
                      char *error, size_t error_capacity)
{
    int status = 0;
    const int output = open(output_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    pid_t child;

    if (output < 0) {
        snprintf(error, error_capacity, "%s: %s", output_path, strerror(errno));
        return false;
    }
    child = fork();
    if (child < 0) {
        snprintf(error, error_capacity, "fork: %s", strerror(errno));
        close(output);
        return false;
    }
    if (child == 0) {
        const int input = open("/dev/null", O_RDONLY);

        if (input >= 0) {
            dup2(input, 0);
        }
        dup2(output, 1);
        dup2(output, 2);
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
    close(output);
    if (waitpid(child, &status, 0) < 0) {
        snprintf(error, error_capacity, "waitpid: %s", strerror(errno));
        return false;
    }
    if (WIFEXITED(status) && WEXITSTATUS(status) == 127) {
        snprintf(error, error_capacity, "%s: cannot be started", argv[0]);
        return false;
    }
    *exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return true;
}

#endif
