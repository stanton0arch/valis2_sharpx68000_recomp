/*
 * Native code runtime: what native.c and rewrite.c share.
 */
#ifndef V2_NATIVE_NATIVE_INTERNAL_H
#define V2_NATIVE_NATIVE_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "native/native.h"

enum { V2_NATIVE_MAX_SLOTS = 32 };

typedef struct v2_native_slot {
    const v2_native_module *m;
    uint32_t text; /* where the program's text is */
    bool active;
    uint64_t activations;
    uint64_t entries;
    uint64_t mismatches;
} v2_native_slot;

/* A memory write or a device access during a compared run. */
typedef struct v2_native_journal_entry {
    uint32_t address;
    uint32_t value; /* written or read */
    uint32_t old;   /* main memory: the byte before the write */
    uint64_t cycle;
    uint8_t size; /* 1 or 2 */
    uint8_t write;
    uint8_t device; /* 1: device access, 0: main memory write */
} v2_native_journal_entry;

typedef struct v2_native_journal {
    v2_native_journal_entry *e;
    size_t count;
    size_t capacity;
    bool overflow;
} v2_native_journal;

typedef struct v2_native_rewrites v2_native_rewrites;

struct v2_native {
    v2_m68k_cpu *cpu;
    v2_native_slot slots[V2_NATIVE_MAX_SLOTS];
    size_t count;
    v2_native_slot *last;
    uint8_t *ram;
    uint32_t ram_size;

    /* Comparison mode. */
    bool check;
    bool checking; /* a compared native run is under way (or was cut short) */
    v2_m68k_bus real_bus;
    uint32_t real_read_size;
    uint32_t real_write_size;
    v2_native_journal native_log; /* native run: memory writes and device accesses */
    v2_native_journal replay_log; /* interpreter run: memory writes */
    size_t replay_next;           /* next device access of native_log to replay */
    bool replay_differs;
    char replay_problem[160];
    uint64_t checks;
    uint64_t differed;
    uint64_t abandoned;

    /* Rewritten routines (rewrite.c), NULL until attached. */
    v2_native_shadow shadow;
    v2_native_rewrites *rewrites;
};

/* rewrite.c: detaches the rewritten routines and frees what they used. */
void v2_native_rewrites_free(v2_native *n);
/* rewrite.c: logs the comparisons of the rewritten routines. */
void v2_native_rewrites_log(const v2_native *n);
/* rewrite.c: a program's code is gone (another loaded over it): its rewrites under way end. */
void v2_native_rewrites_program_gone(v2_native *n, const v2_native_module *m);
/* rewrite.c: the routines under way and the time model, for v2_native_save_state. */
bool v2_native_rewrites_save(const v2_native *n, v2_blob *b, const char **why);
bool v2_native_rewrites_load(v2_native *n, v2_blob_reader *r, const char **why);

#endif
