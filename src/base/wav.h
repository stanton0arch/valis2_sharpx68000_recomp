/*
 * WAV file writer: 16-bit PCM, any rate and channel count. The header sizes
 * are written when the file is closed; a file left unclosed still holds its
 * samples.
 */
#ifndef V2_BASE_WAV_H
#define V2_BASE_WAV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct v2_wav {
    FILE *file;
    uint32_t rate;
    uint16_t channels;
    uint64_t frames; /* written so far */
    bool full;       /* the 4 GiB limit of the format was reached: later samples are dropped */
    bool failed;     /* a write failed */
} v2_wav;

/* Creates or truncates the file; false (errno set) when it cannot be created. */
bool v2_wav_open(v2_wav *w, const char *path, uint32_t rate, uint16_t channels);

/* Appends frames of interleaved samples. */
bool v2_wav_write(v2_wav *w, const int16_t *samples, size_t frames);

/* Completes the header and closes the file; false when anything failed. */
bool v2_wav_close(v2_wav *w);

#endif
