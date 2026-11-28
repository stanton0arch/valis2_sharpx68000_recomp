/*
 * State shared by the system service modules (hle.c, iocs.c, dos.c).
 */
#ifndef V2_HLE_HLE_INTERNAL_H
#define V2_HLE_HLE_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "base/compiler.h"
#include "hle/fdd.h"
#include "hle/hle.h"
#include "hle/trace.h"

/* Entry points in the IPL ROM area; executing one calls back into C. */
#define HLE_IOCS_ENTRY(n) (V2_ROM_BASE + 2u * (uint32_t)(n))            /* $FE0000-$FE01FE */
#define HLE_VECTOR_ENTRY(v) (V2_ROM_BASE + 0x200u + 2u * (uint32_t)(v)) /* $FE0200-$FE03FE */
#define HLE_IOCS_RETURN (V2_ROM_BASE + 0x400u)  /* end of an IOCS routine reached by TRAP #15 */
#define HLE_PROCESS_EXIT (V2_ROM_BASE + 0x402u) /* top-level RTS of a program */
#define HLE_HOOK_END (V2_ROM_BASE + 0x404u)

/* System memory, below the first program (Human68k's place). */
enum {
    HLE_IOCS_TABLE = 0x000400,
    HLE_KEY_MATRIX = 0x000800, /* IOCS work: state of the 16 key groups */
    HLE_ENVIRONMENT = 0x027000,
    HLE_ENVIRONMENT_SIZE = 0x400,
    HLE_SYSTEM_STACK = 0x028000, /* top of the supervisor stack of the system */
    HLE_USER_MEMORY = 0x028000   /* first memory block */
};

enum {
    DOS_MAX_BLOCKS = 64,
    DOS_MAX_PROCESSES = 8,
    DOS_MAX_FILES = 32,
    DOS_FIRST_FILE = 5,
    DOS_PSP_SIZE = 0x100
};

typedef struct dos_block {
    uint32_t start; /* memory header address; the data follows 16 bytes later */
    uint32_t end;   /* end of the block (exclusive) */
    uint32_t owner; /* PSP of the owning process */
} dos_block;

typedef struct dos_process {
    uint32_t psp; /* memory block of the process: header, process information, program */
    char name[32];
    uint32_t entry;
    uint32_t program_end; /* end of the bss */
    uint32_t block_end;
    uint32_t command_line;
    uint32_t environment;
    /* Parent context, restored when this process ends. */
    uint32_t d[8];
    uint32_t a[7];
    uint32_t usp;
    uint32_t ssp;
    uint16_t sr;
    uint32_t return_pc;
} dos_process;

typedef struct dos_file {
    bool used;
    uint32_t owner; /* PSP of the process that opened it */
    unsigned drive;
    uint8_t *data;
    size_t size;
    size_t position;
    unsigned mode;
    char name[80];
} dos_file;

struct v2_hle {
    v2_machine *m;
    v2_disk_set *disks;
    v2_fdd fdd;
    v2_trace trace;
    bool trace_ready;

    /* DOS */
    dos_block block[DOS_MAX_BLOCKS];
    size_t block_count;
    uint32_t memory_end;
    dos_process process[DOS_MAX_PROCESSES];
    size_t process_count;
    dos_file file[DOS_MAX_FILES];
    unsigned current_drive;
    uint32_t dos_caller; /* address of the DOS call being served */

    /* IOCS */
    unsigned text_x, text_y;
    unsigned text_color;
    unsigned text_lead; /* first byte of a Shift-JIS character being output, or 0 */
    bool cursor_on;
    bool font_size_warned;
    unsigned apage;
    int crt_mode;
    uint8_t keys[16];

    /* Statistics */
    uint64_t iocs_count[256];
    uint64_t dos_count[256];
    uint64_t vector_count[256];
    uint8_t iocs_logged[256];
    uint8_t dos_logged[256];
    uint8_t vector_logged[256];
    unsigned b_super_nested;

    /* Outcome */
    bool stopped;
    char stop_reason[256];
};

/* Memory helpers (through the bus, I/O included). */
uint8_t hle_read8(v2_hle *h, uint32_t address);
uint16_t hle_read16(v2_hle *h, uint32_t address);
uint32_t hle_read32(v2_hle *h, uint32_t address);
void hle_write8(v2_hle *h, uint32_t address, uint8_t value);
void hle_write16(v2_hle *h, uint32_t address, uint16_t value);
void hle_write32(v2_hle *h, uint32_t address, uint32_t value);
/* Copies a NUL-terminated string from memory; returns its length. */
size_t hle_read_string(v2_hle *h, uint32_t address, char *out, size_t capacity);
/* Copies memory to and from host buffers (RAM directly, other areas through the bus). */
void hle_copy_out(v2_hle *h, uint32_t address, uint8_t *out, size_t size);
void hle_copy_in(v2_hle *h, uint32_t address, const uint8_t *data, size_t size);
/* Printable form of a Shift-JIS or ASCII string for the log (non-ASCII bytes as \xHH). */
void hle_printable(const char *text, char *out, size_t capacity);

/*
 * Serves a supervisor/user mode switch made from an exception (IOCS _B_SUPER,
 * DOS _SUPER): stack 0 enters supervisor mode keeping the caller's stack and
 * returns the previous supervisor stack pointer; another value returns to user
 * mode with that supervisor stack pointer. The caller resumes at return_pc.
 */
void hle_super(v2_hle *h, uint32_t stack, uint32_t return_pc);

/* Stops the machine with an error, logging the CPU state. */
void hle_fatal(v2_hle *h, const char *format, ...) V2_PRINTF_LIKE(2, 3);
/* Logs the CPU registers and the last executed addresses at the given level. */
void hle_log_cpu(v2_hle *h, int level);
/* Name of the program that holds an address ("VAL1", "?"), for messages. */
const char *hle_module_at(const v2_hle *h, uint32_t address);

/* A program now occupies [text, text + size): traces and identifies it. */
void hle_program_loaded(v2_hle *h, const char *name, uint32_t text, uint32_t size,
                        uint32_t listing_base);

/*
 * Disk the game wants in a drive when it ejects the disk there, or 0 when not
 * known; caller_pc is the return address of the _B_EJECT call.
 */
unsigned hle_wanted_disk(v2_hle *h, unsigned drive, uint32_t caller_pc);

/* IOCS call n with the registers of the caller; returns false to retry later (waiting). */
bool iocs_call(v2_hle *h, unsigned number);
void iocs_init(v2_hle *h);

/* DOS layer. */
void dos_init(v2_hle *h);
/*
 * DOS call $FFnn from a line-F exception; args points to the caller's
 * arguments. Returns true when the call returns to its caller with result in
 * D0; false when it already moved the CPU elsewhere (program start or end).
 */
bool dos_call(v2_hle *h, unsigned number, uint32_t args, uint32_t *result);
/* Loads and starts the first program, as Human68k does after booting. */
bool dos_start_boot_program(v2_hle *h, const char *path);
/* Ends the current process as _EXIT does (top-level RTS). */
void dos_exit_process(v2_hle *h, unsigned code);
void dos_shutdown(v2_hle *h);

#endif
