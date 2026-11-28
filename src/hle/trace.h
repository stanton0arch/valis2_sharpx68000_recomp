/*
 * Execution trace: which instruction addresses ran, per program.
 *
 * The interpreter marks every instruction address it starts in a bitmap of
 * the whole address space (native code does not: with it, the trace shows
 * the code that still ran on the interpreter). Programs come and go at the same addresses (the overlays all
 * load at $8000, the sound driver lands where GLANG ran), so the trace keeps
 * a record per program: when a program becomes active over a range, whatever
 * ran there before is credited to the program that was there, and the range
 * starts afresh.
 *
 * Programs are recognised by comparing memory with the game's programs read
 * from the disk images; this also checks that what the game unpacked itself
 * (GLANG by VBOOT, the overlays by VAL1) is byte for byte the program the
 * extraction tools produce.
 *
 * The trace file lists one executed instruction per line, "MODULE<TAB>ADDRESS",
 * with the addresses numbered as in the listings and sources of valis2_disasm
 * (relocatable programs at their analysis base). Runs accumulate: the file is
 * read back and merged before being written.
 */
#ifndef V2_HLE_TRACE_H
#define V2_HLE_TRACE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "disk/disk_set.h"
#include "m68k/m68k_cpu.h"

enum { V2_TRACE_MAX_MODULES = 24, V2_TRACE_KNOWN_MAX = 16 };

typedef struct v2_trace_module {
    char name[16];
    uint32_t start;        /* runtime address of the first byte of the text */
    uint32_t size;         /* text and data bytes covered */
    uint32_t listing_base; /* listing address of the first byte of the text */
    uint8_t *bitmap;       /* one bit per even offset */
    bool active;
    unsigned activations;
    size_t previous; /* instructions read back from the trace file */
} v2_trace_module;

typedef struct v2_trace_known {
    char name[16];
    uint8_t *file; /* .X file, or unpacked .Z image (header included) */
    size_t size;
    uint32_t text_size;
    uint32_t data_size;
    uint32_t load_address; /* .Z: address of the text; .X: 0 */
    uint32_t listing_base; /* .X: analysis base */
    bool relocatable;
    uint32_t crc; /* CRC-32 of file */
} v2_trace_known;

typedef struct v2_trace {
    v2_m68k_cpu *cpu;
    uint8_t *exec_map;
    v2_trace_module module[V2_TRACE_MAX_MODULES];
    size_t count;
    v2_trace_known known[V2_TRACE_KNOWN_MAX];
    size_t known_count;
    uint64_t unattributed;
} v2_trace;

/* Allocates the bitmap, attaches it to the CPU and reads the game's programs from the disks. */
bool v2_trace_init(v2_trace *t, v2_m68k_cpu *cpu, const v2_disk_set *disks);
void v2_trace_free(v2_trace *t);

/* The known program called name (ignoring case), or NULL. */
const v2_trace_known *v2_trace_find(const v2_trace *t, const char *name);

/*
 * Identifies the absolute (.Z) program whose header and text are in RAM at
 * header_address. Returns NULL when none matches. The data section may differ
 * (data patched by the game, or damaged by a faulty load, which the count then
 * reveals): the number of differing data bytes goes to data_differences (may
 * be NULL).
 */
const v2_trace_known *v2_trace_identify(const v2_trace *t, const uint8_t *ram, size_t ram_size,
                                        uint32_t header_address, size_t *data_differences);

/* Program `name` now occupies [start, start + size); listing_base numbers its first byte. */
void v2_trace_activate(v2_trace *t, const char *name, uint32_t start, uint32_t size,
                       uint32_t listing_base);

/* Merges with the existing trace file (if any), writes it and logs a summary per program. */
bool v2_trace_write(v2_trace *t, const char *path);

#endif
