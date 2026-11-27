/*
 * CRC-32, processed four bits at a time: a 16-entry table is small enough to
 * write out and fast enough for disk-sized inputs.
 */
#include "base/crc32.h"

/* k_nibble_table[n] is the CRC register update for the 4-bit value n. */
static const uint32_t k_nibble_table[16] = {
    0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u,
    0x4DB26158u, 0x5005713Cu, 0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
    0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu,
};

uint32_t v2_crc32_update(uint32_t crc, const void *data, size_t size)
{
    const uint8_t *p = data;

    crc = ~crc;
    while (size-- > 0) {
        crc ^= *p++;
        crc = (crc >> 4) ^ k_nibble_table[crc & 15u];
        crc = (crc >> 4) ^ k_nibble_table[crc & 15u];
    }
    return ~crc;
}

uint32_t v2_crc32(const void *data, size_t size)
{
    return v2_crc32_update(0, data, size);
}
