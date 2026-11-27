/*
 * Compiler portability helpers shared by every module.
 */
#ifndef V2_BASE_COMPILER_H
#define V2_BASE_COMPILER_H

#define V2_STR_(x) #x
#define V2_STR(x) V2_STR_(x)

#define V2_ARRAY_COUNT(a) (sizeof(a) / sizeof((a)[0]))

/* Lets the compiler check printf-style format strings against their arguments. */
#if defined(__GNUC__) || defined(__clang__)
#define V2_PRINTF_LIKE(format_index, first_arg)                                                    \
    __attribute__((format(printf, format_index, first_arg)))
#else
#define V2_PRINTF_LIKE(format_index, first_arg)
#endif

#if defined(__clang__)
#define V2_COMPILER_NAME                                                                           \
    "clang " V2_STR(__clang_major__) "." V2_STR(__clang_minor__) "." V2_STR(__clang_patchlevel__)
#elif defined(__GNUC__)
#define V2_COMPILER_NAME                                                                           \
    "gcc " V2_STR(__GNUC__) "." V2_STR(__GNUC_MINOR__) "." V2_STR(__GNUC_PATCHLEVEL__)
#elif defined(_MSC_VER)
#define V2_COMPILER_NAME "msvc " V2_STR(_MSC_VER)
#else
#define V2_COMPILER_NAME "unknown compiler"
#endif

#endif
