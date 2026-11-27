/*
 * Human68k program files (.X, .Z).
 */
#include "formats/human_exe.h"

#include <string.h>

#include "base/bytes.h"

/* The 68000 drives a 24-bit address bus. */
#define ADDRESS_SPACE UINT64_C(0x1000000)

typedef struct reloc_cursor {
    const uint8_t *table;
    size_t size;
    size_t position;
    uint32_t offset;   /* last relocated location, from the start of the text */
    uint32_t last_end; /* first byte after the last relocated location */
} reloc_cursor;

/* Returns 1 and the next location, 0 at the end of the table, -1 if the table is invalid. */
static int next_relocation(reloc_cursor *c, uint32_t image_size, uint32_t *offset, unsigned *width)
{
    uint32_t distance;

    if (c->position >= c->size) {
        return 0;
    }
    if (c->position + 2 > c->size) {
        return -1;
    }
    distance = v2_read_be16(c->table + c->position);
    c->position += 2;
    if (distance == 0) {
        /* Padding: nothing but zeros may follow. */
        while (c->position < c->size) {
            if (c->table[c->position++] != 0) {
                return -1;
            }
        }
        return 0;
    }
    if (distance == 1) {
        if (c->position + 4 > c->size) {
            return -1;
        }
        distance = v2_read_be32(c->table + c->position);
        c->position += 4;
    }
    *width = (distance & 1u) ? 2u : 4u;
    distance &= ~(uint32_t)1;
    if (distance > image_size - c->offset) {
        return -1;
    }
    c->offset += distance;
    if ((c->offset & 1u) != 0 || c->offset < c->last_end || *width > image_size - c->offset) {
        return -1;
    }
    c->last_end = c->offset + *width;
    *offset = c->offset;
    return 1;
}

static void start_relocations(reloc_cursor *c, const uint8_t *file, const v2_exe_info *info)
{
    c->table = file + info->image_offset + info->text_size + info->data_size;
    c->size = info->reloc_size;
    c->position = 0;
    c->offset = 0;
    c->last_end = 0;
}

v2_exe_format v2_exe_detect(const uint8_t *file, size_t size)
{
    if (size >= V2_EXE_X_HEADER_SIZE && file[0] == 'H' && file[1] == 'U') {
        return V2_EXE_X;
    }
    if (size >= V2_EXE_Z_HEADER_SIZE && file[0] == 0x60 && file[1] == 0x1A) {
        return V2_EXE_Z;
    }
    return V2_EXE_UNKNOWN;
}

static v2_exe_status parse_x(const uint8_t *file, size_t size, v2_exe_info *info)
{
    const uint64_t debug =
        (uint64_t)v2_read_be32(file + 0x20) + v2_read_be32(file + 0x24) + v2_read_be32(file + 0x28);
    uint64_t end;
    reloc_cursor cursor;
    uint32_t offset;
    unsigned width;
    int step;

    info->format = V2_EXE_X;
    info->load_mode = file[3];
    info->base = v2_read_be32(file + 0x04);
    info->entry = v2_read_be32(file + 0x08);
    info->text_size = v2_read_be32(file + 0x0C);
    info->data_size = v2_read_be32(file + 0x10);
    info->bss_size = v2_read_be32(file + 0x14);
    info->reloc_size = v2_read_be32(file + 0x18);
    info->symbol_size = v2_read_be32(file + 0x1C);
    info->debug_size = (debug > UINT32_MAX) ? UINT32_MAX : (uint32_t)debug;
    info->bind_offset = v2_read_be32(file + 0x3C);
    info->image_offset = V2_EXE_X_HEADER_SIZE;

    if (info->bind_offset != 0) {
        return V2_EXE_BOUND;
    }
    end = (uint64_t)V2_EXE_X_HEADER_SIZE + info->text_size + info->data_size + info->reloc_size +
          info->symbol_size + debug;
    if (end > size) {
        return V2_EXE_TRUNCATED;
    }
    info->trailing_bytes = size - (size_t)end;
    if (info->load_mode > 2 ||
        (uint64_t)info->text_size + info->data_size + info->bss_size > ADDRESS_SPACE ||
        info->entry < info->base || info->entry - info->base >= info->text_size ||
        (info->entry & 1u) != 0) {
        return V2_EXE_BAD_HEADER;
    }
    if ((info->reloc_size & 1u) != 0) {
        return V2_EXE_BAD_RELOCATION;
    }
    start_relocations(&cursor, file, info);
    while ((step = next_relocation(&cursor, info->text_size + info->data_size, &offset, &width)) >
           0) {
        ++info->reloc_count;
        info->reloc_word_count += (width == 2) ? 1u : 0u;
    }
    return (step < 0) ? V2_EXE_BAD_RELOCATION : V2_EXE_OK;
}

static v2_exe_status parse_z(const uint8_t *file, size_t size, v2_exe_info *info)
{
    uint64_t end;

    info->format = V2_EXE_Z;
    info->text_size = v2_read_be32(file + 0x02);
    info->data_size = v2_read_be32(file + 0x06);
    info->bss_size = v2_read_be32(file + 0x0A);
    info->base = v2_read_be32(file + 0x16);
    info->entry = info->base;
    info->image_offset = V2_EXE_Z_HEADER_SIZE;

    end = (uint64_t)V2_EXE_Z_HEADER_SIZE + info->text_size + info->data_size;
    if (end > size) {
        return V2_EXE_TRUNCATED;
    }
    info->trailing_bytes = size - (size_t)end;
    if ((info->base & 1u) != 0 || info->text_size == 0 ||
        (uint64_t)info->base + info->text_size + info->data_size + info->bss_size > ADDRESS_SPACE) {
        return V2_EXE_BAD_HEADER;
    }
    return V2_EXE_OK;
}

v2_exe_status v2_exe_parse(const uint8_t *file, size_t size, v2_exe_info *info)
{
    memset(info, 0, sizeof *info);
    switch (v2_exe_detect(file, size)) {
    case V2_EXE_X:
        return parse_x(file, size, info);
    case V2_EXE_Z:
        return parse_z(file, size, info);
    case V2_EXE_UNKNOWN:
        break;
    }
    return V2_EXE_NOT_EXECUTABLE;
}

v2_exe_status v2_exe_load(const uint8_t *file, size_t size, const v2_exe_info *info,
                          uint32_t load_address, uint8_t *dest, size_t dest_size)
{
    const uint32_t image_size = info->text_size + info->data_size;
    const uint32_t delta = load_address - info->base; /* modulo 2^32, like the CPU */

    if ((uint64_t)image_size + info->bss_size > dest_size) {
        return V2_EXE_BUFFER_TOO_SMALL;
    }
    if ((uint64_t)info->image_offset + image_size > size) {
        return V2_EXE_TRUNCATED;
    }
    if (info->format == V2_EXE_Z && load_address != info->base) {
        return V2_EXE_NOT_RELOCATABLE;
    }
    memcpy(dest, file + info->image_offset, image_size);
    memset(dest + image_size, 0, info->bss_size);

    if (info->format == V2_EXE_X) {
        reloc_cursor cursor;
        uint32_t offset;
        unsigned width;
        int step;

        if ((uint64_t)info->image_offset + image_size + info->reloc_size > size) {
            return V2_EXE_TRUNCATED;
        }
        start_relocations(&cursor, file, info);
        while ((step = next_relocation(&cursor, image_size, &offset, &width)) > 0) {
            if (width == 4) {
                v2_write_be32(dest + offset, v2_read_be32(dest + offset) + delta);
            } else {
                v2_write_be16(dest + offset, (uint16_t)(v2_read_be16(dest + offset) + delta));
            }
        }
        if (step < 0) {
            return V2_EXE_BAD_RELOCATION;
        }
    }
    return V2_EXE_OK;
}

v2_exe_status v2_exe_relocations(const uint8_t *file, size_t size, const v2_exe_info *info,
                                 v2_exe_reloc_visitor visit, void *context)
{
    reloc_cursor cursor;
    uint32_t offset;
    unsigned width;
    int step;

    if (info->format != V2_EXE_X) {
        return V2_EXE_OK;
    }
    if ((uint64_t)info->image_offset + info->text_size + info->data_size + info->reloc_size >
        size) {
        return V2_EXE_TRUNCATED;
    }
    start_relocations(&cursor, file, info);
    while ((step = next_relocation(&cursor, info->text_size + info->data_size, &offset, &width)) >
           0) {
        visit(context, offset, width);
    }
    return step < 0 ? V2_EXE_BAD_RELOCATION : V2_EXE_OK;
}

const char *v2_exe_status_text(v2_exe_status status)
{
    switch (status) {
    case V2_EXE_OK:
        return "ok";
    case V2_EXE_NOT_EXECUTABLE:
        return "not a Human68k program";
    case V2_EXE_TRUNCATED:
        return "sections extend past the end of the file";
    case V2_EXE_BAD_HEADER:
        return "inconsistent header";
    case V2_EXE_BAD_RELOCATION:
        return "invalid relocation table";
    case V2_EXE_BOUND:
        return "BIND-ed file (several programs)";
    case V2_EXE_NOT_RELOCATABLE:
        return "absolute program requested at another address";
    case V2_EXE_BUFFER_TOO_SMALL:
        return "destination buffer too small";
    }
    return "unknown error";
}

const char *v2_exe_format_name(v2_exe_format format)
{
    switch (format) {
    case V2_EXE_X:
        return ".X";
    case V2_EXE_Z:
        return ".Z";
    case V2_EXE_UNKNOWN:
        break;
    }
    return "unknown";
}
