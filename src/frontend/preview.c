/*
 * Raw view of the video memories.
 */
#include "frontend/preview.h"

#include "base/bytes.h"

/* GRBi word (5 bits per channel and a shared intensity bit) to 0x00RRGGBB. */
static uint32_t grbi_to_rgb(uint16_t c)
{
    const unsigned g = ((c >> 10) & 0x3Eu) | (c & 1u);
    const unsigned r = ((c >> 5) & 0x3Eu) | (c & 1u);
    const unsigned b = (c & 0x3Fu);
    const unsigned r8 = r << 2 | r >> 4;
    const unsigned g8 = g << 2 | g >> 4;
    const unsigned b8 = b << 2 | b >> 4;

    return (uint32_t)(r8 << 16 | g8 << 8 | b8);
}

void v2_preview_draw(const v2_machine *m, uint32_t *pixels, int width, int height)
{
    const unsigned mode = (m->crtc[20] >> 8) & 3u;
    const bool graphics_on = (m->vc[2] & 0x1Fu) != 0;
    const bool text_on = (m->vc[2] & 0x20u) != 0;
    uint32_t graphic_palette[256];
    uint32_t text_palette[16];

    for (unsigned i = 0; i < 256; ++i) {
        graphic_palette[i] = grbi_to_rgb(v2_read_be16(m->palette + 2 * i));
    }
    for (unsigned i = 0; i < 16; ++i) {
        text_palette[i] = grbi_to_rgb(v2_read_be16(m->palette + 0x200 + 2 * i));
    }
    for (int y = 0; y < V2_PREVIEW_HEIGHT && y < height; ++y) {
        uint32_t *row = pixels + (size_t)y * (size_t)width;
        const uint8_t *text = m->tvram + (size_t)y * 128u;

        for (int x = 0; x < V2_PREVIEW_WIDTH && x < width; ++x) {
            const uint16_t word = m->gvram[(size_t)y * 512u + (size_t)x];
            const unsigned bit = 7u - ((unsigned)x & 7u);
            const size_t byte = (size_t)x >> 3;
            unsigned index = 0;
            uint32_t colour = 0;

            if (graphics_on) {
                if (mode == 3) {
                    colour = word != 0 ? grbi_to_rgb(word) : 0;
                } else if (mode == 0) {
                    colour = graphic_palette[word & 0xFu];
                } else {
                    colour = graphic_palette[word & 0xFFu];
                }
            }
            if (text_on) {
                for (unsigned plane = 0; plane < 4; ++plane) {
                    if ((text[plane * 0x20000u + byte] >> bit) & 1u) {
                        index |= 1u << plane;
                    }
                }
                if (index != 0) {
                    colour = text_palette[index];
                }
            }
            row[x] = colour;
        }
    }
}
