/*
 * WAV file writer.
 */
#include "base/wav.h"

#include <string.h>

#include "base/bytes.h"
#include "base/fs.h"

enum { HEADER_SIZE = 44 };

static const uint64_t k_data_limit = 0xFFFFFFFFull - HEADER_SIZE;

static void build_header(uint8_t header[HEADER_SIZE], uint32_t rate, uint16_t channels,
                         uint32_t data_size)
{
    const uint16_t block = (uint16_t)(channels * 2u);

    memcpy(header, "RIFF", 4);
    v2_write_le32(header + 4, data_size + HEADER_SIZE - 8u);
    memcpy(header + 8, "WAVEfmt ", 8);
    v2_write_le32(header + 16, 16); /* format chunk size */
    v2_write_le16(header + 20, 1);  /* PCM */
    v2_write_le16(header + 22, channels);
    v2_write_le32(header + 24, rate);
    v2_write_le32(header + 28, rate * block);
    v2_write_le16(header + 32, block);
    v2_write_le16(header + 34, 16); /* bits per sample */
    memcpy(header + 36, "data", 4);
    v2_write_le32(header + 40, data_size);
}

bool v2_wav_open(v2_wav *w, const char *path, uint32_t rate, uint16_t channels)
{
    uint8_t header[HEADER_SIZE];

    memset(w, 0, sizeof *w);
    w->rate = rate;
    w->channels = channels;
    w->file = v2_fs_open(path, "wb");
    if (w->file == NULL) {
        return false;
    }
    build_header(header, rate, channels, 0);
    if (fwrite(header, 1, sizeof header, w->file) != sizeof header) {
        w->failed = true;
    }
    return true;
}

bool v2_wav_write(v2_wav *w, const int16_t *samples, size_t frames)
{
    const size_t block = (size_t)w->channels * 2u;
    uint8_t buffer[4096];
    size_t done = 0;

    if (w->file == NULL || w->failed) {
        return false;
    }
    if (w->full) {
        return true;
    }
    if ((w->frames + frames) * block > k_data_limit) {
        frames = (size_t)(k_data_limit / block - w->frames);
        w->full = true;
    }
    while (done < frames) {
        size_t count = frames - done;
        size_t bytes = 0;

        if (count > sizeof buffer / block) {
            count = sizeof buffer / block;
        }
        for (size_t i = 0; i < count * w->channels; ++i) {
            v2_write_le16(buffer + bytes, (uint16_t)samples[done * w->channels + i]);
            bytes += 2;
        }
        if (fwrite(buffer, 1, bytes, w->file) != bytes) {
            w->failed = true;
            return false;
        }
        done += count;
    }
    w->frames += frames;
    return true;
}

bool v2_wav_close(v2_wav *w)
{
    bool ok = !w->failed;

    if (w->file == NULL) {
        return false;
    }
    if (ok) {
        uint8_t header[HEADER_SIZE];

        build_header(header, w->rate, w->channels,
                     (uint32_t)(w->frames * (uint64_t)w->channels * 2u));
        ok = fseek(w->file, 0, SEEK_SET) == 0 &&
             fwrite(header, 1, sizeof header, w->file) == sizeof header;
    }
    if (fclose(w->file) != 0) {
        ok = false;
    }
    w->file = NULL;
    return ok;
}
