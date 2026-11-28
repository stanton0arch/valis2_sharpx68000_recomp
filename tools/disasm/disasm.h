/*
 * valis2_disasm: static analysis of the game's 68000 programs.
 *
 * Each program (module) is analysed in its own address space, at the address
 * it runs at (.Z programs) or at its link address (.X programs). References
 * that leave a module are classified against every module and against the
 * X68000 memory map.
 *
 * The analysis is a recursive descent from the entry points. Each decoded
 * instruction has one of three confidence levels:
 *   proven   reached from an entry point through direct control flow, jump
 *            tables of known size, constant registers or handler installations;
 *   table    reached through a jump table whose size had to be guessed (the
 *            dispatch is proven, the number of entries is not);
 *   pointer  reached from a code address found in data or stored by an
 *            instruction, after a plausibility check.
 * Non-proven code is decoded only when it looks like real code (valid
 * instructions ending with a return or a jump, no overlap with known data).
 */
#ifndef V2_TOOLS_DISASM_DISASM_H
#define V2_TOOLS_DISASM_DISASM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "disk/disk_set.h"
#include "formats/human_exe.h"
#include "m68k/m68k.h"

enum {
    MAX_MODULES = 16,
    MODULE_NAME_CAPACITY = 16,
    MAX_CODE_LIKE = 12,
    LABEL_CAPACITY = 40 /* longest label, with its terminating NUL */
};

/* Attributes of each byte of a module image. */
enum {
    ATTR_CODE = 1u << 0,        /* part of a decoded instruction */
    ATTR_INSN = 1u << 1,        /* first byte of an instruction */
    ATTR_PROBABLE = 1u << 2,    /* code at the table or pointer confidence level */
    ATTR_DATA = 1u << 3,        /* accessed as data */
    ATTR_LABEL = 1u << 4,       /* target of a reference */
    ATTR_FUNC = 1u << 5,        /* target of a call */
    ATTR_ENTRY = 1u << 6,       /* entry point: start, handler, table entry */
    ATTR_RELOC = 1u << 7,       /* first byte of a long patched by a relocation (.X) */
    ATTR_POINTER = 1u << 8,     /* first byte of a long holding an address of the module */
    ATTR_TABLE = 1u << 9,       /* part of a jump or offset table */
    ATTR_INVALID = 1u << 10,    /* a control flow reached bytes that are not an instruction */
    ATTR_RELOC_WORD = 1u << 11, /* first byte of a word patched by a relocation (.X) */
    ATTR_GUESSED = 1u << 12     /* code at the pointer confidence level (with ATTR_PROBABLE) */
};

/* Confidence levels, from the most to the least certain. */
enum { CONF_PROVEN = 0, CONF_TABLE = 1, CONF_POINTER = 2, CONF_LEVELS = 3 };

/* Listing mark of a confidence level: ' ', '~' or '?'. */
char confidence_mark(unsigned level);
const char *confidence_name(unsigned level);
unsigned attr_confidence(uint16_t attr);

typedef struct xref {
    uint32_t from; /* address of the referencing instruction or pointer */
    uint32_t to;
    uint8_t kind; /* xref_kind */
} xref;

typedef enum xref_kind {
    XREF_CALL,
    XREF_JUMP,
    XREF_BRANCH,
    XREF_READ,
    XREF_WRITE,
    XREF_ADDRESS, /* address taken: LEA, PEA, immediate, PC-relative base */
    XREF_POINTER, /* long in data holding the address */
    XREF_TABLE    /* jump table entry */
} xref_kind;

typedef enum event_kind {
    EV_IOCS,        /* TRAP #15 */
    EV_DOS,         /* $FFxx */
    EV_TRAP,        /* TRAP #0 to #14 */
    EV_HARDWARE,    /* access to an address above main RAM, or to the system area below $2000 */
    EV_VECTOR,      /* exception vector or IOCS table entry written, or a handler installed */
    EV_EXTERNAL,    /* reference to main RAM outside the module */
    EV_INDIRECT,    /* indirect jump or call left unresolved */
    EV_TABLE,       /* jump table resolved */
    EV_PRIVILEGED,  /* supervisor-only instruction */
    EV_SELF_WRITE,  /* write into the module's own text section */
    EV_INVALID,     /* a control flow reached an invalid instruction */
    EV_CONFLICT,    /* a control flow reached the middle of an instruction */
    EV_LINE_A,      /* $Axxx opcode reached */
    EV_NONCANONICAL /* instruction with bits the 68000 ignores */
} event_kind;

enum { EVENT_TEXT_CAPACITY = 96, EVENT_ARGS = 4 };

typedef struct event {
    uint8_t kind;   /* event_kind */
    uint8_t module; /* index in the analysis */
    uint8_t access; /* V2_ACC_* */
    uint8_t size;   /* access size in bytes */
    uint8_t mnemonic;
    uint8_t confidence; /* CONF_* of the code holding the event */
    bool value_known;
    uint8_t args_known; /* bit i: args[i] is known */
    uint32_t pc;
    uint32_t address;          /* accessed address, vector address, table base, target */
    int32_t number;            /* IOCS/DOS/trap number (-1: unknown), vector number, entry count */
    uint32_t value;            /* written value or handler address */
    uint32_t args[EVENT_ARGS]; /* IOCS: d1 d2 d3 a1; DOS: stack longs/words from the top */
    char text[EVENT_TEXT_CAPACITY];
} event;

typedef struct named_address {
    uint32_t address;
    const char *name; /* points into the analysis hints */
} named_address;

typedef struct module {
    char name[MODULE_NAME_CAPACITY];
    char path[64]; /* file on its disk */
    unsigned disk;
    bool packed; /* stored as .A68 */
    bool present;
    v2_exe_info exe;
    uint8_t header[V2_EXE_X_HEADER_SIZE]; /* first bytes of the program file */
    size_t header_size;                   /* V2_EXE_X_HEADER_SIZE or V2_EXE_Z_HEADER_SIZE */
    named_address *names;                 /* names given by hints, sorted by address */
    size_t name_count;
    uint32_t base;     /* address of the text section */
    uint32_t text_end; /* first address after the text */
    uint32_t data_end; /* first address after the data */
    uint32_t end;      /* first address after the bss */
    uint32_t entry;
    uint8_t *image; /* end - base bytes; the bss reads as zeros */
    uint16_t *attr; /* one per image byte */
    xref *xrefs;
    size_t xref_count;
    size_t xref_capacity;
    char error[128];
    /* Statistics filled by the analysis. */
    unsigned insns[CONF_LEVELS]; /* instructions per confidence level */
    unsigned functions;
    unsigned entries;
    /* Text not decoded as instructions: runs of bytes ("gaps"), and those whose
       first bytes look like code nothing reaches. */
    unsigned gap_count;
    unsigned gap_bytes;
    unsigned code_like_count;
    unsigned code_like_bytes;
    struct {
        uint32_t start;
        uint32_t size;
    } code_like[MAX_CODE_LIKE];
    /* Coverage: one byte per image byte, 1 where an instruction was seen
       starting in an execution trace (NULL when no trace was read). */
    uint8_t *executed;
} module;

/*
 * HINT_VOLATILE: instruction extension words the program rewrites while it
 * runs (displacements patched by a loop, for instance); the analysis decodes
 * them as they are on the disk, the recompiler reads them from memory.
 */
typedef enum hint_kind {
    HINT_ENTRY,
    HINT_NORETURN,
    HINT_DATA,
    HINT_NAME,
    HINT_VOLATILE
} hint_kind;

enum { MAX_HINTS = 512 };

typedef struct hint {
    uint8_t kind; /* hint_kind */
    uint8_t module;
    uint32_t start;
    uint32_t end;               /* HINT_DATA, HINT_VOLATILE: first address after the range */
    char name[LABEL_CAPACITY]; /* HINT_NAME: label replacing the generated one */
} hint;

typedef struct analysis {
    module modules[MAX_MODULES];
    size_t module_count;
    event *events;
    size_t event_count;
    size_t event_capacity;
    hint hints[MAX_HINTS];
    size_t hint_count;
    bool speculate;  /* follow heuristic code pointers */
    unsigned rounds; /* heuristic rounds run */
} analysis;

/* ---- modules.c */

/* Loads the game's programs from the disk set. Returns the number loaded. */
size_t modules_load(analysis *a, const v2_disk_set *set);
void modules_free(analysis *a);
/* Module whose text, data or bss holds address (excluding `except`), or NULL. */
const module *modules_find(const analysis *a, uint32_t address, const module *except);
/* True when address is in [base, end) of m. */
bool module_contains(const module *m, uint32_t address);
/*
 * Reads a hints file. Each line: MODULE entry ADDRESS | MODULE noreturn ADDRESS |
 * MODULE data START END | MODULE name ADDRESS LABEL | MODULE volatile START END;
 * '#' starts a comment; addresses in hexadecimal. Returns false if the file
 * cannot be read; bad lines are logged and skipped.
 */
bool modules_read_hints(analysis *a, const char *path, unsigned *applied);
/*
 * Gives the names of the name hints to their addresses, once the analysis is
 * done: each named address becomes a label. Names on addresses inside an
 * instruction, or outside the module, are logged and ignored.
 */
void modules_apply_names(analysis *a);

/* ---- analyze.c */

void analyze_all(analysis *a);

/* ---- listing.c */

/* Label of an address of a module, or false if it has none. */
bool listing_label(const module *m, uint32_t address, char *out, size_t capacity);
bool listing_write(const analysis *a, size_t module_index, const char *path);
bool listing_write_symbols(const analysis *a, const char *path);

/* Shared by the listings and the sources. */

enum { COMMENT_CAPACITY = 512 };

/* Comment describing what the analysis found at an instruction (system calls, registers...). */
void listing_describe(const analysis *a, size_t module_index, uint32_t pc, char *out,
                      size_t capacity);
/* Cross-references to an address, "from kind, from kind (+n)"; empty when there is none. */
void listing_xrefs(const module *m, uint32_t address, char *out, size_t capacity);

typedef enum data_kind {
    DATA_POINTER, /* a long holding an address */
    DATA_STRING,  /* printable ASCII, maybe followed by its NUL */
    DATA_SJIS,    /* Shift-JIS text, maybe followed by its NUL */
    DATA_BYTES
} data_kind;

typedef struct data_item {
    data_kind kind;
    uint32_t length;   /* bytes, including the NUL of a terminated text */
    uint32_t text;     /* DATA_STRING and DATA_SJIS: bytes of text */
    bool terminated;   /* the text is followed by a NUL */
} data_item;

/* First address after pc where a data line must stop: code, label or pointer. */
uint32_t listing_data_break(const module *m, uint32_t pc, uint32_t limit);
/* Next data item at pc, which ends before stop. pointer tells whether a long holds an address. */
data_item listing_data_item(const module *m, uint32_t pc, uint32_t stop, bool pointer);

/* ---- source.c */

/*
 * Writes a reassemblable source of a module, in the Motorola syntax of vasm.
 * Assembled as described in its header, it gives back the program file byte
 * for byte (the unpacked contents for a packed .A68 file). Returns false when
 * the file cannot be written; *problems counts what the source cannot
 * reproduce (each one is logged).
 */
bool source_write(const analysis *a, size_t module_index, const char *path, unsigned *problems);

/* ---- report.c */

bool report_write(const analysis *a, const v2_disk_set *set, const char *path);
bool report_write_events(const analysis *a, const char *path);

/* ---- coverage.c */

typedef struct coverage_input {
    unsigned files;
    unsigned lines;       /* executed addresses read */
    unsigned unknown;     /* addresses of a program the analysis does not know ("?") */
    unsigned outside;     /* addresses outside their program */
} coverage_input;

/*
 * Reads an execution trace written by valis2 ("MODULE<TAB>ADDRESS" lines,
 * addresses numbered as in the listings) and marks the executed instructions
 * of the analysed programs. Several traces add up. False when the file cannot
 * be read.
 */
bool coverage_read(analysis *a, const char *path, coverage_input *input);

/*
 * Writes the coverage report (what ran of what the analysis found, code that
 * only the traces revealed, routines never entered) and the reference code map
 * (every instruction known to the analysis or seen running, with its origin).
 */
bool coverage_write_report(const analysis *a, const coverage_input *input, const char *path);
bool coverage_write_map(const analysis *a, const char *path);

/* ---- shared helpers */

uint16_t attr_at(const module *m, uint32_t address);
void xref_add(module *m, uint32_t from, uint32_t to, xref_kind kind);
event *event_add(analysis *a, event_kind kind, size_t module_index, uint32_t pc);
const char *event_kind_name(event_kind kind);
const char *xref_kind_name(xref_kind kind);

#endif
