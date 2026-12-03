/*
 * The start menu's picture made smaller by averaging (artwork.h).
 */
#include "frontend/artwork.h"

#include <math.h>
#include <stdlib.h>

/* The source pixels a dot of one axis covers: the first, how many, and the share of each. */
typedef struct spans {
    int *first;
    int *count;
    float *weight; /* per_dot of them for each dot, summing to 1 */
    int per_dot;
} spans;

static void spans_free(spans *s)
{
    free(s->first);
    free(s->count);
    free(s->weight);
    s->first = NULL;
    s->count = NULL;
    s->weight = NULL;
}

/* The spans of an axis of `from` pixels shown as `to` dots (to <= from). */
static bool spans_make(spans *s, int from, int to)
{
    const double scale = (double)from / (double)to;

    s->per_dot = (int)ceil(scale) + 1;
    s->first = malloc((size_t)to * sizeof *s->first);
    s->count = malloc((size_t)to * sizeof *s->count);
    s->weight = malloc((size_t)to * (size_t)s->per_dot * sizeof *s->weight);
    if (s->first == NULL || s->count == NULL || s->weight == NULL) {
        spans_free(s);
        return false;
    }
    for (int d = 0; d < to; ++d) {
        const double start = d * scale;
        const double end = (d + 1) * scale;
        int i = (int)floor(start);
        int n = 0;

        s->first[d] = i;
        for (; i < from && (double)i < end && n < s->per_dot; ++i, ++n) {
            const double low = start > i ? start : (double)i;
            const double high = end < i + 1 ? end : (double)(i + 1);

            s->weight[(size_t)d * (size_t)s->per_dot + (size_t)n] = (float)((high - low) / scale);
        }
        s->count[d] = n;
    }
    return true;
}

static uint32_t clamp_byte(float value)
{
    const float rounded = value + 0.5f;

    return rounded <= 0.0f ? 0u : rounded >= 255.0f ? 255u : (uint32_t)rounded;
}

bool v2_artwork_scale(const uint32_t *src, int src_width, int src_height, uint32_t *dst,
                      int dst_width, int dst_height)
{
    spans across = {0};
    spans down = {0};
    float *rows; /* src_height rows of dst_width dots: alpha and the colours times alpha */

    if (src == NULL || dst == NULL || src_width <= 0 || src_height <= 0 || dst_width <= 0 ||
        dst_height <= 0 || dst_width > src_width || dst_height > src_height) {
        return false;
    }
    rows = malloc((size_t)src_height * (size_t)dst_width * 4u * sizeof *rows);
    if (rows == NULL || !spans_make(&across, src_width, dst_width) ||
        !spans_make(&down, src_height, dst_height)) {
        free(rows);
        spans_free(&across);
        return false;
    }
    /* Each row made narrower. */
    for (int y = 0; y < src_height; ++y) {
        const uint32_t *line = src + (size_t)y * (size_t)src_width;

        for (int x = 0; x < dst_width; ++x) {
            const float *w = across.weight + (size_t)x * (size_t)across.per_dot;
            float sum[4] = {0.0f, 0.0f, 0.0f, 0.0f};

            for (int n = 0; n < across.count[x]; ++n) {
                const uint32_t p = line[across.first[x] + n];
                const float alpha = (float)(p >> 24) * w[n];

                sum[0] += alpha;
                sum[1] += (float)((p >> 16) & 0xFFu) * alpha;
                sum[2] += (float)((p >> 8) & 0xFFu) * alpha;
                sum[3] += (float)(p & 0xFFu) * alpha;
            }
            for (int c = 0; c < 4; ++c) {
                rows[((size_t)y * (size_t)dst_width + (size_t)x) * 4u + (size_t)c] = sum[c];
            }
        }
    }
    /* Then the rows made fewer. */
    for (int y = 0; y < dst_height; ++y) {
        const float *w = down.weight + (size_t)y * (size_t)down.per_dot;

        for (int x = 0; x < dst_width; ++x) {
            float sum[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            uint32_t pixel = 0;

            for (int n = 0; n < down.count[y]; ++n) {
                const float *p =
                    rows + ((size_t)(down.first[y] + n) * (size_t)dst_width + (size_t)x) * 4u;

                for (int c = 0; c < 4; ++c) {
                    sum[c] += p[c] * w[n];
                }
            }
            if (sum[0] > 0.0f) {
                pixel = clamp_byte(sum[0]) << 24 | clamp_byte(sum[1] / sum[0]) << 16 |
                        clamp_byte(sum[2] / sum[0]) << 8 | clamp_byte(sum[3] / sum[0]);
            }
            dst[(size_t)y * (size_t)dst_width + (size_t)x] = pixel;
        }
    }
    free(rows);
    spans_free(&across);
    spans_free(&down);
    return true;
}
