/*
 * Running another program and waiting for it.
 */
#ifndef V2_TOOLS_COMMON_PROCESS_H
#define V2_TOOLS_COMMON_PROCESS_H

#include <stdbool.h>
#include <stddef.h>

/*
 * Runs argv[0] with the arguments argv[1..] (NULL-terminated, UTF-8) and
 * waits for it to end. argv[0] is searched in the PATH when it holds no
 * directory. Its standard output and error both go to output_path, created or
 * truncated; its standard input is empty. Returns false when the program
 * cannot be started (error then says why); otherwise *exit_code is its exit
 * code.
 */
bool tool_run_process(const char *const *argv, const char *output_path, int *exit_code,
                      char *error, size_t error_capacity);

#endif
