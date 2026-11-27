/*
 * CRC-32 as used by ZIP, PNG and ROM databases (reflected polynomial
 * 0xEDB88320, initial value and final XOR 0xFFFFFFFF).
 */
#ifndef V2_BASE_CRC32_H
#define V2_BASE_CRC32_H

#include <stddef.h>
#include <stdint.h>

/* Continues a CRC over more data. Start with crc = 0. */
uint32_t v2_crc32_update(uint32_t crc, const void *data, size_t size);
uint32_t v2_crc32(const void *data, size_t size);

#endif
