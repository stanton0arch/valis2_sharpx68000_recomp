/*
 * Raw view of the video memories.
 */
#include "frontend/preview.h"

#include "base/bytes.h"
#include "video/video.h"

void v2_preview_draw(const v2_machine *m, uint32_t *pixels, int width, int height)
{
    /* Distinct colours for the 16 text colour indexes; 0 stays black. */
    static const uint32_t text_colours[16] = {
        0x000000, 0x4080FF, 0xFF4040, 0xFF40FF, 0x40FF40, 0x40FFFF, 0xFFFF40, 0xFFFFFF,
        0x808080, 0x2040A0, 0xA02020, 0xA020A0, 0x20A020, 0x20A0A0, 0xA0A020, 0xC0C0C0};
    const unsigned mode = (m->crtc[20] >> 8) & 3u;
    uint32_t graphic_palette[256];

    for (unsigned i = 0; i < 256; ++i) {
        graphic_palette[i] = v2_video_grbi_to_rgb(v2_read_be16(m->palette + 2 * i));
    }
    for (int y = 0; y < V2_PREVIEW_HEIGHT && y < height; ++y) {
        uint32_t *row = pixels + (size_t)y * (size_t)width;
        const uint8_t *text = m->tvram + (size_t)y * 128u;

        for (int x = 0; x < 512 && x < width; ++x) {
            const uint16_t word = y < 512 ? m->gvram[(size_t)y * 512u + (size_t)x] : 0;

            if (y >= 512) {
                row[x] = 0x202020;
            } else if (mode == 3) {
                row[x] = v2_video_grbi_to_rgb(word);
            } else if (mode == 0) {
                row[x] = graphic_palette[word & 0xFu];
            } else {
                row[x] = graphic_palette[word & 0xFFu];
            }
        }
        for (int x = 0; x < 1024 && x + 512 < width; ++x) {
            const unsigned bit = 7u - ((unsigned)x & 7u);
            const size_t byte = (size_t)x >> 3;
            unsigned index = 0;

            for (unsigned plane = 0; plane < 4; ++plane) {
                if ((text[plane * 0x20000u + byte] >> bit) & 1u) {
                    index |= 1u << plane;
                }
            }
            row[512 + x] = text_colours[index];
        }
    }
}
