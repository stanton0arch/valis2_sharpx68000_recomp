/*
 * Human68k program files.
 *
 * .X (magic "HU"): relocatable program. 64-byte header, all big-endian:
 *   0x00 word  magic 0x4855          0x18 long  relocation table size
 *   0x02 byte  reserved              0x1C long  symbol table size
 *   0x03 byte  load mode             0x20 long  SCD line information size
 *   0x04 long  base address          0x24 long  SCD symbol information size
 *   0x08 long  entry address         0x28 long  SCD string table size
 *   0x0C long  text size             0x2C       reserved (16 bytes)
 *   0x10 long  data size             0x3C long  bound module list offset
 *   0x14 long  bss size
 * then text, data, relocation table, symbols and debug information.
 * The entry address is in the same address space as the base address: the
 * entry point lies at (entry - base) bytes into the text section.
 *
 * Relocation table: a list of big-endian words, each the distance from the
 * previous relocated location (the first one from the start of the text). A
 * word of 1 means that the distance follows as a long. An odd distance marks
 * a 16-bit location (the low bit is not part of the distance); otherwise the
 * location is a 32-bit address. Loading at address A adds (A - base) to each.
 *
 * .Z (magic 0x601A): absolute program, loaded at a fixed address. 28-byte
 * header: magic, text size, data size, bss size (longs), eight reserved bytes,
 * load address (long), 0xFFFF. Text and data follow; execution starts at the
 * first byte of the text.
 */
#ifndef V2_FORMATS_HUMAN_EXE_H
#define V2_FORMATS_HUMAN_EXE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { V2_EXE_X_HEADER_SIZE = 0x40, V2_EXE_Z_HEADER_SIZE = 0x1C };

typedef enum v2_exe_format { V2_EXE_UNKNOWN = 0, V2_EXE_X, V2_EXE_Z } v2_exe_format;

typedef struct v2_exe_info {
    v2_exe_format format;
    unsigned load_mode; /* .X: 0 normal, 1 smallest free block, 2 high memory */
    uint32_t base;      /* address the program was linked for (.Z: load address) */
    uint32_t entry;     /* entry point, same address space as base */
    uint32_t text_size;
    uint32_t data_size;
    uint32_t bss_size;
    uint32_t reloc_size;
    uint32_t symbol_size;
    uint32_t debug_size;   /* .X: SCD line, symbol and string blocks together */
    uint32_t bind_offset;  /* .X: non-zero for BIND-ed files */
    uint32_t image_offset; /* file offset of the text section */
    size_t reloc_count;
    size_t reloc_word_count; /* 16-bit relocations among reloc_count */
    size_t trailing_bytes;   /* bytes after the last section */
} v2_exe_info;

typedef enum v2_exe_status {
    V2_EXE_OK = 0,
    V2_EXE_NOT_EXECUTABLE,  /* no known magic */
    V2_EXE_TRUNCATED,       /* sections extend past the end of the file */
    V2_EXE_BAD_HEADER,      /* inconsistent sizes or addresses */
    V2_EXE_BAD_RELOCATION,  /* relocation outside text/data, unaligned or overlapping */
    V2_EXE_BOUND,           /* BIND-ed container, not a single program */
    V2_EXE_NOT_RELOCATABLE, /* .Z requested at another address than its own */
    V2_EXE_BUFFER_TOO_SMALL
} v2_exe_status;

v2_exe_format v2_exe_detect(const uint8_t *file, size_t size);
v2_exe_status v2_exe_parse(const uint8_t *file, size_t size, v2_exe_info *info);

/*
 * Builds the memory image of a parsed program for load_address: text and data
 * with relocations applied, then bss cleared. dest_size must cover
 * text + data + bss.
 */
v2_exe_status v2_exe_load(const uint8_t *file, size_t size, const v2_exe_info *info,
                          uint32_t load_address, uint8_t *dest, size_t dest_size);

/*
 * Calls visit for every relocated location of a parsed .X program, in
 * ascending order: offset from the start of the text, width 2 or 4. Returns
 * V2_EXE_BAD_RELOCATION if the table is invalid, V2_EXE_OK otherwise (also for
 * .Z programs, which have none).
 */
typedef void (*v2_exe_reloc_visitor)(void *context, uint32_t offset, unsigned width);
v2_exe_status v2_exe_relocations(const uint8_t *file, size_t size, const v2_exe_info *info,
                                 v2_exe_reloc_visitor visit, void *context);

const char *v2_exe_status_text(v2_exe_status status);
const char *v2_exe_format_name(v2_exe_format format);

#endif
