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
    HLE_KEY_MATRIX = 0x000800,  /* IOCS work: state of the 16 key groups */
    HLE_ADPCM_CHAIN = 0x000C00, /* IOCS work: DMA array chain of a long _ADPCMOUT */
    HLE_ADPCM_CHAIN_ENTRIES = 170,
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
    /* Parent context, restored when this process ends (data and address registers are not). */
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
    unsigned sector_size; /* of its disk, for the access times (0: not timed) */
    long buffered;        /* last sector of the file read in part (kept by the system), or -1 */
} dos_file;

/* Calls whose completion waits for the drives (disk access times). */
enum { HLE_CALL_IOCS = 0x000, HLE_CALL_DOS = 0x100 };

typedef enum hle_timing {
    HLE_TIMING_NEW,  /* first time this call asks: its access time is to be computed */
    HLE_TIMING_WAIT, /* still waiting: the call must be retried */
    HLE_TIMING_DONE  /* its time has elapsed: the call completes now */
} hle_timing;

typedef struct hle_wait {
    bool active;
    unsigned call;   /* HLE_CALL_IOCS + IOCS number, or HLE_CALL_DOS + DOS number */
    uint32_t frame;  /* stack pointer of the call, which tells a nested call apart */
    uint64_t until;  /* CPU cycle at which the call completes */
} hle_wait;

/* The console's cursor and colour (IOCS _B_LOCATE, _B_COLOR, _B_PRINT...). */
typedef struct hle_console {
    unsigned x, y;
    unsigned color;
    unsigned lead; /* first byte of a Shift-JIS character being output, or 0 */
} hle_console;

struct v2_hle {
    v2_machine *m;
    v2_disk_set *disks;
    v2_fdd fdd;
    v2_trace trace;
    bool trace_ready;
    v2_hle_program_observer program_observer;
    void *program_context;
    v2_hle_return_site return_site;
    void *return_site_context;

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
    hle_console console;
    hle_console shadow_console; /* that of the runs alone (v2_hle_shadow_begin) */
    bool cursor_on;
    bool font_size_warned;
    unsigned apage;
    int crt_mode;
    uint8_t keys[16];
    uint8_t forced_keys[16]; /* held on behalf of the player (start options) */

    /* Start options of the main program and of the opening. */
    v2_hle_start start;
    bool start_seen;
    bool glang_seen;

    /* Call waiting for the drives. */
    hle_wait wait;
    uint64_t wait_cycles; /* total time calls spent waiting */

    /* Text drawn with _FNTADR glyphs, gathered until a pause (log of the texts and their times). */
    char glyph_text[256];
    size_t glyph_length;
    uint64_t glyph_first_frame;
    uint64_t glyph_last_cycle;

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

/*
 * Disk timing of the call being served (call = HLE_CALL_IOCS or HLE_CALL_DOS
 * plus its number). A call first gets HLE_TIMING_NEW: it computes the cycle at
 * which its disk accesses end and passes it to hle_call_delay(). While that
 * time has not come the call gets HLE_TIMING_WAIT and must return without
 * effect, to be retried (interrupts are served meanwhile); then it gets
 * HLE_TIMING_DONE and completes.
 */
hle_timing hle_call_timing(v2_hle *h, unsigned call);
/* Records the end of the call's accesses; true when it is already reached (no wait). */
bool hle_call_delay(v2_hle *h, unsigned call, uint64_t until);

/* Stops the machine with an error, logging the CPU state. */
void hle_fatal(v2_hle *h, const char *format, ...) V2_PRINTF_LIKE(2, 3);
/* Logs the CPU registers and the last executed addresses at the given level. */
void hle_log_cpu(v2_hle *h, int level);
/* Name of the program that holds an address ("VAL1", "?"), for messages. */
const char *hle_module_at(const v2_hle *h, uint32_t address);

/* State of key group n (scan codes 8n to 8n+7) as the programs see it. */
uint8_t hle_key_group(const v2_hle *h, unsigned n);

/*
 * A program now occupies [text, text + size): traces it and tells the program
 * observer. file_crc: CRC-32 of its file, 0 for a program not of the game.
 */
void hle_program_loaded(v2_hle *h, const char *name, uint32_t text, uint32_t size,
                        uint32_t listing_base, uint32_t file_crc);

/*
 * Disk the game wants in a drive when it ejects the disk there, or 0 when not
 * known; caller_pc is the return address of the _B_EJECT call.
 */
unsigned hle_wanted_disk(v2_hle *h, unsigned drive, uint32_t caller_pc);
/* A return address stacked for the system, as the game's code would have it (v2_hle_set_return_site). */
uint32_t hle_return_site(const v2_hle *h, uint32_t address);

/* IOCS call n with the registers of the caller; returns false to retry later (waiting). */
bool iocs_call(v2_hle *h, unsigned number);
/*
 * IOCS call n completed on cpu without its effects, for v2_hle_shadow_call:
 * the results it would return (from the state as it is), the registers it
 * takes in inputs. False for the calls that cannot be completed so.
 */
bool iocs_shadow_call(v2_hle *h, v2_m68k_cpu *cpu, unsigned number, uint16_t *inputs);
/* _B_SUPER on cpu, the frame of its TRAP #15 on the stack; count: a call of the program. */
void hle_super_on(v2_hle *h, v2_m68k_cpu *cpu, uint32_t stack, uint32_t return_pc, bool count);
void iocs_init(v2_hle *h);
/* Logs the text being drawn with _FNTADR glyphs, if any. */
void iocs_flush_glyph_text(v2_hle *h);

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
