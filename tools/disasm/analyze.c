/*
 * Recursive-descent analysis of one module at a time.
 *
 * Tracing follows the control flow from a start address until the flow ends
 * (return, unconditional jump, invalid instruction) or reaches code already
 * decoded. Along a straight run of instructions, a small constant tracker
 * remembers the registers loaded with known values and the values pushed on
 * the stack. It resolves:
 *   - IOCS call numbers (D0 before TRAP #15) and their register arguments;
 *   - DOS call arguments (pushed before the $FFxx word), file names included;
 *   - handler addresses given to the system (A1 for IOCS, stack for _INTVCS,
 *     longs written to the vector table);
 *   - indirect jumps and calls through a register loaded with an address;
 *   - accesses to I/O registers through an address register.
 * The tracker forgets everything at the start of each run and after calls:
 * a value it reports is one the code provably set just before.
 *
 * Jump tables are recognised from the instructions just before an indexed
 * jump: a table of branch instructions, a table of word offsets read with
 * MOVE.W, or a table of long pointers read with MOVEA.L. A CMP #n / Bcc bound
 * check on the index register, when present, gives the number of entries.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"
#include "base/compiler.h"
#include "base/log.h"
#include "disasm/disasm.h"
#include "x68k/x68k_names.h"

#define LOG_TAG "disasm"

enum { STACK_DEPTH = 8, WINDOW = 16, MAX_TABLE_ENTRIES = 256, PLAUSIBLE_RUN = 64, MAX_ROUNDS = 8 };

typedef enum work_kind {
    WORK_ENTRY,
    WORK_CALL,
    WORK_JUMP,
    WORK_BRANCH,
    WORK_TABLE,
    WORK_POINTER
} work_kind;

typedef struct work {
    uint32_t address;
    uint8_t kind;
} work;

typedef struct worklist {
    work *items;
    size_t count;
    size_t capacity;
} worklist;

/*
 * A register's value: known (in its low 1, 2 or 4 bytes), or unknown. An
 * unknown value may still be described symbolically, which is what jump
 * tables need:
 *   REG_INDEXED     the value is base + an unknown index (after "adda d0,a0"
 *                   on a known a0, or "lea 0(a0,d0.w),a1");
 *   REG_FROM_TABLE  the value was loaded from the table at base (after
 *                   "movea.l (a0),a1" on an indexed a0).
 * index records the index register (0-15), when known.
 */
enum { REG_PLAIN = 0, REG_INDEXED, REG_FROM_TABLE, NO_INDEX = 0xFF };

typedef struct reg {
    uint32_t value; /* the value, or the base address of REG_INDEXED and REG_FROM_TABLE */
    uint8_t known;  /* low bytes known: 0, 1, 2 or 4 */
    uint8_t kind;   /* REG_*, when known is 0 */
    uint8_t index;
} reg;

typedef struct stack_entry {
    uint32_t value;
    uint8_t size;
    bool known;
} stack_entry;

typedef struct tracker {
    reg r[16]; /* D0-D7, A0-A7 */
    stack_entry stack[STACK_DEPTH];
    unsigned depth; /* entries pushed since the stack contents became unknown */
} tracker;

typedef struct window_entry {
    v2_m68k_insn insn;
    uint32_t ea[2]; /* address of each memory operand (base address for indexed modes) */
    bool ea_known[2];
} window_entry;

/* A jump table read during a pass: where it ends, and whether its size was guessed. */
typedef struct table_record {
    uint32_t base;
    uint32_t end; /* first address after the last entry */
    uint16_t count;
    bool guessed;
} table_record;

typedef struct table_list {
    table_record *items;
    size_t count;
    size_t capacity;
} table_list;

typedef struct context {
    analysis *a;
    size_t index;
    module *m;
    table_list tables;           /* tables read in this pass */
    const table_list *confirmed; /* guessed tables whose size the previous pass confirmed */
    worklist lists[CONF_LEVELS]; /* pending addresses, by confidence level */
    tracker t;
    window_entry window[WINDOW];
    unsigned window_count; /* entries in the current run, newest at window_count - 1 */
    unsigned confidence;   /* of the current trace */
    bool changed;
} context;

/* ---------------------------------------------------------------------------------------------
 * Shared helpers
 */

char confidence_mark(unsigned level)
{
    return level == CONF_PROVEN ? ' ' : (level == CONF_TABLE ? '~' : '?');
}

const char *confidence_name(unsigned level)
{
    return level == CONF_PROVEN ? "proven" : (level == CONF_TABLE ? "table" : "pointer");
}

unsigned attr_confidence(uint16_t attr)
{
    if ((attr & ATTR_PROBABLE) == 0) {
        return CONF_PROVEN;
    }
    return (attr & ATTR_GUESSED) ? CONF_POINTER : CONF_TABLE;
}

/* Level of code reached through a jump table of guessed size from the current trace. */
static unsigned guessed_level(const context *c)
{
    return c->confidence > CONF_TABLE ? c->confidence : CONF_TABLE;
}

void xref_add(module *m, uint32_t from, uint32_t to, xref_kind kind)
{
    if (m->xref_count == m->xref_capacity) {
        const size_t capacity = m->xref_capacity ? m->xref_capacity * 2 : 1024;
        xref *grown = realloc(m->xrefs, capacity * sizeof *grown);

        if (grown == NULL) {
            return;
        }
        m->xrefs = grown;
        m->xref_capacity = capacity;
    }
    m->xrefs[m->xref_count].from = from;
    m->xrefs[m->xref_count].to = to;
    m->xrefs[m->xref_count].kind = (uint8_t)kind;
    ++m->xref_count;
}

event *event_add(analysis *a, event_kind kind, size_t module_index, uint32_t pc)
{
    event *e;

    if (a->event_count == a->event_capacity) {
        const size_t capacity = a->event_capacity ? a->event_capacity * 2 : 1024;
        event *grown = realloc(a->events, capacity * sizeof *grown);

        if (grown == NULL) {
            return NULL;
        }
        a->events = grown;
        a->event_capacity = capacity;
    }
    e = &a->events[a->event_count++];
    memset(e, 0, sizeof *e);
    e->kind = (uint8_t)kind;
    e->module = (uint8_t)module_index;
    e->pc = pc;
    e->number = -1;
    return e;
}

const char *event_kind_name(event_kind kind)
{
    static const char *const names[] = {
        "iocs",  "dos",        "trap",       "hardware", "vector",   "external", "indirect",
        "table", "privileged", "self_write", "invalid",  "conflict", "line_a",   "noncanonical"};

    return (unsigned)kind < V2_ARRAY_COUNT(names) ? names[kind] : "?";
}

const char *xref_kind_name(xref_kind kind)
{
    static const char *const names[] = {"call",  "jump",    "branch",  "read",
                                        "write", "address", "pointer", "table"};

    return (unsigned)kind < V2_ARRAY_COUNT(names) ? names[kind] : "?";
}

static void work_push(worklist *w, uint32_t address, work_kind kind)
{
    if (w->count == w->capacity) {
        const size_t capacity = w->capacity ? w->capacity * 2 : 256;
        work *grown = realloc(w->items, capacity * sizeof *grown);

        if (grown == NULL) {
            return;
        }
        w->items = grown;
        w->capacity = capacity;
    }
    w->items[w->count].address = address;
    w->items[w->count].kind = (uint8_t)kind;
    ++w->count;
}

static uint16_t *attr_ref(module *m, uint32_t address)
{
    return &m->attr[address - m->base];
}

static bool in_image(const module *m, uint32_t address, unsigned size)
{
    return address >= m->base && address + size <= m->data_end && address + size > address;
}

static bool in_text(const module *m, uint32_t address)
{
    return address >= m->base && address < m->text_end;
}

static bool is_noreturn(const context *c, uint32_t address)
{
    for (size_t i = 0; i < c->a->hint_count; ++i) {
        const hint *h = &c->a->hints[i];

        if (h->module == c->index && h->kind == HINT_NORETURN && h->start == address) {
            return true;
        }
    }
    return false;
}

static bool is_hinted_data(const context *c, uint32_t address)
{
    for (size_t i = 0; i < c->a->hint_count; ++i) {
        const hint *h = &c->a->hints[i];

        if (h->module == c->index && h->kind == HINT_DATA && address >= h->start &&
            address < h->end) {
            return true;
        }
    }
    return false;
}

/*
 * Names what lies at an address outside the module: the text or data of other
 * programs first, then their bss, then the memory map.
 */
static void describe_external(const analysis *a, const module *self, uint32_t address, char *out,
                              size_t capacity)
{
    const module *owners[MAX_MODULES];
    size_t count = 0;
    size_t length;

    /* A .Z file loaded with its header just below the text: the header's first word,
       $601A, is a BRA.S over the header to the text. */
    for (size_t i = 0; i < a->module_count; ++i) {
        const module *m = &a->modules[i];

        if (m != self && m->present && m->exe.format == V2_EXE_Z &&
            address + V2_EXE_Z_HEADER_SIZE == m->base) {
            owners[count++] = m;
        }
    }
    if (count > 0) {
        length = (size_t)snprintf(out, capacity, ".Z header of ");
        for (size_t i = 0; i < count && length + 1 < capacity; ++i) {
            length += (size_t)snprintf(out + length, capacity - length, "%s%s", i > 0 ? "/" : "",
                                       owners[i]->name);
        }
        if (length + 1 < capacity) {
            snprintf(out + length, capacity - length, " (its $601A word branches to $%06X)",
                     (unsigned)(address + V2_EXE_Z_HEADER_SIZE));
        }
        return;
    }
    for (size_t i = 0; i < a->module_count; ++i) {
        const module *m = &a->modules[i];

        if (m != self && m->present && address >= m->base && address < m->data_end) {
            owners[count++] = m;
        }
    }
    if (count == 0) {
        for (size_t i = 0; i < a->module_count; ++i) {
            const module *m = &a->modules[i];

            if (m != self && module_contains(m, address)) {
                owners[count++] = m;
            }
        }
    }
    if (count == 0) {
        const v2_io_area *area = v2_io_area_of(address);

        snprintf(out, capacity, "%s", area->description);
        return;
    }
    out[0] = '\0';
    length = 0;
    for (size_t i = 0; i < count && length + 1 < capacity; ++i) {
        const module *m = owners[i];
        const char *section =
            address < m->text_end ? "text" : (address < m->data_end ? "data" : "bss");

        snprintf(out + length, capacity - length, "%s%s %s", i > 0 ? ", " : "", m->name, section);
        length = strlen(out);
    }
}

/* ---------------------------------------------------------------------------------------------
 * Constant tracker
 */

static void tracker_reset(tracker *t)
{
    memset(t, 0, sizeof *t);
}

static void reg_set(reg *r, uint32_t value, unsigned bytes)
{
    if (r->known == 0) {
        r->value = 0;
    }
    r->kind = REG_PLAIN;
    if (bytes >= 4) {
        r->value = value;
        r->known = 4;
        return;
    }
    {
        const uint32_t mask = bytes == 1 ? 0xFFu : 0xFFFFu;

        r->value = (r->value & ~mask) | (value & mask);
        if (r->known < bytes) {
            r->known = (uint8_t)bytes;
        }
    }
}

static void reg_forget(reg *r)
{
    r->known = 0;
    r->kind = REG_PLAIN;
    r->index = NO_INDEX;
}

static void reg_symbolic(reg *r, unsigned kind, uint32_t base, unsigned index)
{
    r->known = 0;
    r->kind = (uint8_t)kind;
    r->value = base & V2_M68K_ADDRESS_MASK;
    r->index = (uint8_t)index;
}

/* Index register of an operand as a register number 0-15, for symbolic values. */
static unsigned operand_register(const v2_m68k_operand *o)
{
    if (o->mode == V2_AM_DN) {
        return o->reg;
    }
    if (o->mode == V2_AM_AN) {
        return 8u + o->reg;
    }
    return NO_INDEX;
}

static bool reg_value(const tracker *t, unsigned index, unsigned bytes, uint32_t *value)
{
    if (t->r[index].known < bytes) {
        return false;
    }
    *value = t->r[index].value;
    return true;
}

static void stack_reset(tracker *t)
{
    t->depth = 0;
}

static void stack_push(tracker *t, uint32_t value, unsigned size, bool known)
{
    if (t->depth == STACK_DEPTH) {
        memmove(&t->stack[0], &t->stack[1], (STACK_DEPTH - 1) * sizeof t->stack[0]);
        --t->depth;
    }
    t->stack[t->depth].value = value;
    t->stack[t->depth].size = (uint8_t)size;
    t->stack[t->depth].known = known;
    ++t->depth;
}

static unsigned access_size(const v2_m68k_insn *insn)
{
    return insn->size == V2_SIZE_NONE ? 4u : insn->size;
}

/* Address of a memory operand with the registers known before the instruction. */
static bool resolve_ea(const tracker *t, const v2_m68k_insn *insn, const v2_m68k_operand *o,
                       uint32_t *address)
{
    uint32_t base;

    switch (o->mode) {
    case V2_AM_ABS_W:
    case V2_AM_ABS_L:
    case V2_AM_PC_DISP:
    case V2_AM_PC_INDEX:
        *address = o->value & V2_M68K_ADDRESS_MASK;
        return true;
    case V2_AM_AN_IND:
    case V2_AM_AN_POST:
        if (!reg_value(t, 8u + o->reg, 4, &base)) {
            return false;
        }
        *address = base & V2_M68K_ADDRESS_MASK;
        return true;
    case V2_AM_AN_PRE: {
        unsigned size = access_size(insn);

        if (o->reg == 7 && size == 1) {
            size = 2;
        }
        if (!reg_value(t, 8u + o->reg, 4, &base)) {
            return false;
        }
        *address = (base - size) & V2_M68K_ADDRESS_MASK;
        return true;
    }
    case V2_AM_AN_DISP:
    case V2_AM_AN_INDEX:
        if (!reg_value(t, 8u + o->reg, 4, &base)) {
            return false;
        }
        *address = (base + (uint32_t)o->disp) & V2_M68K_ADDRESS_MASK;
        return true;
    default:
        return false;
    }
}

static bool source_value(const tracker *t, const v2_m68k_operand *o, unsigned size, uint32_t *value)
{
    switch (o->mode) {
    case V2_AM_IMM:
        *value = o->value;
        return true;
    case V2_AM_DN:
        return reg_value(t, o->reg, size, value);
    case V2_AM_AN:
        return reg_value(t, 8u + o->reg, 4, value);
    default:
        return false;
    }
}

static uint32_t sign_extend(uint32_t value, unsigned size)
{
    if (size == 1) {
        return (uint32_t)(int32_t)(int8_t)value;
    }
    if (size == 2) {
        return (uint32_t)(int32_t)(int16_t)value;
    }
    return value;
}

static void forget_written(tracker *t, unsigned written)
{
    for (unsigned i = 0; i < 16; ++i) {
        if (written & (1u << i)) {
            reg_forget(&t->r[i]);
        }
    }
}

/*
 * Table loads: "movea.l (a0),a1" with an indexed a0, or "movea.l 0(a0,d0.w),a1"
 * with a known a0. Sets dst to REG_FROM_TABLE and returns true when it applies.
 * A long copy of a register keeps its symbolic value ("movea.l d2,a4").
 */
static bool track_table_load(tracker *t, const v2_m68k_insn *insn, unsigned dst)
{
    const v2_m68k_operand *src = &insn->op[0];
    uint32_t base;

    if (insn->size != V2_SIZE_L) {
        return false;
    }
    switch (src->mode) {
    case V2_AM_DN:
    case V2_AM_AN: {
        const reg *r = &t->r[operand_register(src)];

        if (r->known != 0 || r->kind == REG_PLAIN) {
            return false;
        }
        t->r[dst] = *r;
        return true;
    }
    case V2_AM_AN_IND:
    case V2_AM_AN_POST:
    case V2_AM_AN_DISP: {
        const reg *r = &t->r[8u + src->reg];

        if (r->known != 0 || r->kind != REG_INDEXED) {
            return false;
        }
        reg_symbolic(&t->r[dst], REG_FROM_TABLE, r->value + (uint32_t)src->disp, r->index);
        return true;
    }
    case V2_AM_AN_INDEX:
    case V2_AM_PC_INDEX:
        if (!resolve_ea(t, insn, src, &base)) {
            return false;
        }
        reg_symbolic(&t->r[dst], REG_FROM_TABLE, base, src->index);
        return true;
    default:
        return false;
    }
}

static bool is_push(const v2_m68k_operand *o)
{
    return o->mode == V2_AM_AN_PRE && o->reg == 7;
}

/* Applies the effect of one instruction to the tracker. */
static void track(context *c, const v2_m68k_insn *insn)
{
    tracker *t = &c->t;
    const v2_m68k_operand *src = &insn->op[0];
    const v2_m68k_operand *dst = &insn->op[1];
    const unsigned size = insn->size;
    unsigned written = insn->regs_written;
    bool stack_handled = false;
    uint32_t value = 0;
    uint32_t other = 0;

    switch (insn->mnemonic) {
    case V2_OP_MOVEQ:
        reg_set(&t->r[dst->reg], src->value, 4);
        written = 0;
        break;
    case V2_OP_MOVE:
        if (insn->operand_count < 2) {
            break;
        }
        if (dst->mode == V2_AM_DN) {
            if (source_value(t, src, size, &value)) {
                reg_set(&t->r[dst->reg], value, size);
                written &= ~V2_M68K_REG_D(dst->reg);
            } else if (track_table_load(t, insn, dst->reg)) {
                written &= ~V2_M68K_REG_D(dst->reg);
            } else {
                reg_forget(&t->r[dst->reg]);
            }
        } else if (is_push(dst)) {
            const bool known = source_value(t, src, size, &value);

            stack_push(t, value, size == V2_SIZE_B ? 2u : size, known);
            stack_handled = true;
        }
        break;
    case V2_OP_MOVEA:
        if (source_value(t, src, size, &value)) {
            reg_set(&t->r[8u + dst->reg], sign_extend(value, size), 4);
            written &= ~V2_M68K_REG_A(dst->reg);
        } else if (track_table_load(t, insn, 8u + dst->reg)) {
            written &= ~V2_M68K_REG_A(dst->reg);
        }
        break;
    case V2_OP_LEA:
        if (!resolve_ea(t, insn, src, &value)) {
            break;
        }
        if (src->mode == V2_AM_AN_INDEX || src->mode == V2_AM_PC_INDEX) {
            /* The index is unknown: only the base is. */
            reg_symbolic(&t->r[8u + dst->reg], REG_INDEXED, value, src->index);
        } else {
            reg_set(&t->r[8u + dst->reg], value, 4);
        }
        written &= ~V2_M68K_REG_A(dst->reg);
        break;
    case V2_OP_PEA: {
        const bool known = resolve_ea(t, insn, src, &value);

        stack_push(t, value, 4, known);
        stack_handled = true;
        break;
    }
    case V2_OP_CLR:
        if (src->mode == V2_AM_DN) {
            reg_set(&t->r[src->reg], 0, size);
            written = 0;
        } else if (is_push(src)) {
            stack_push(t, 0, size == V2_SIZE_B ? 2u : size, true);
            stack_handled = true;
        }
        break;
    case V2_OP_ADDQ:
    case V2_OP_SUBQ:
    case V2_OP_ADDA:
    case V2_OP_SUBA:
    case V2_OP_ADDI:
    case V2_OP_SUBI:
    case V2_OP_ADD:
    case V2_OP_SUB: {
        const bool subtract = insn->mnemonic == V2_OP_SUBQ || insn->mnemonic == V2_OP_SUBA ||
                              insn->mnemonic == V2_OP_SUBI || insn->mnemonic == V2_OP_SUB;
        const bool to_address = dst->mode == V2_AM_AN;
        const unsigned index = to_address ? 8u + dst->reg : dst->reg;

        if (dst->mode != V2_AM_DN && !to_address) {
            break;
        }
        if (!source_value(t, src, size, &value)) {
            /* base + unknown register: a table address (adda.w d0,a0) */
            reg *r = &t->r[index];

            if (to_address && !subtract && operand_register(src) != NO_INDEX) {
                if (r->known == 4) {
                    reg_symbolic(r, REG_INDEXED, r->value, operand_register(src));
                    written &= ~(1u << index);
                } else if (r->known == 0 && r->kind == REG_INDEXED) {
                    written &= ~(1u << index);
                }
            }
            break;
        }
        if (to_address) {
            if (insn->mnemonic == V2_OP_ADDA || insn->mnemonic == V2_OP_SUBA) {
                value = sign_extend(value, size);
            }
            if (reg_value(t, index, 4, &other)) {
                reg_set(&t->r[index], subtract ? other - value : other + value, 4);
                written &= ~(1u << index);
            }
        } else if (reg_value(t, index, size, &other)) {
            reg_set(&t->r[index], subtract ? other - value : other + value, size);
            written &= ~(1u << index);
        }
        break;
    }
    case V2_OP_AND:
    case V2_OP_OR:
    case V2_OP_EOR:
    case V2_OP_ANDI:
    case V2_OP_ORI:
    case V2_OP_EORI:
        if (insn->operand_count == 2 && dst->mode == V2_AM_DN &&
            source_value(t, src, size, &value) && reg_value(t, dst->reg, size, &other)) {
            if (insn->mnemonic == V2_OP_AND || insn->mnemonic == V2_OP_ANDI) {
                other &= value;
            } else if (insn->mnemonic == V2_OP_OR || insn->mnemonic == V2_OP_ORI) {
                other |= value;
            } else {
                other ^= value;
            }
            reg_set(&t->r[dst->reg], other, size);
            written &= ~V2_M68K_REG_D(dst->reg);
        }
        break;
    case V2_OP_EXT:
        if (reg_value(t, src->reg, size == V2_SIZE_W ? 1u : 2u, &value)) {
            reg_set(&t->r[src->reg], sign_extend(value, size == V2_SIZE_W ? 1u : 2u), size);
            written = 0;
        }
        break;
    case V2_OP_SWAP:
        if (reg_value(t, src->reg, 4, &value)) {
            reg_set(&t->r[src->reg], value << 16 | value >> 16, 4);
            written = 0;
        }
        break;
    case V2_OP_EXG: {
        const unsigned x = src->mode == V2_AM_DN ? src->reg : 8u + src->reg;
        const unsigned y = dst->mode == V2_AM_DN ? dst->reg : 8u + dst->reg;
        const reg saved = t->r[x];

        t->r[x] = t->r[y];
        t->r[y] = saved;
        written = 0;
        break;
    }
    case V2_OP_BSR:
    case V2_OP_JSR:
        tracker_reset(t);
        return;
    case V2_OP_TRAP:
        if (src->value == 15) {
            /* IOCS: result in D0; some calls also return values in D1, D2 and A1. */
            written |= V2_M68K_REG_D(0) | V2_M68K_REG_D(1) | V2_M68K_REG_D(2) | V2_M68K_REG_A(1);
        } else {
            tracker_reset(t);
            return;
        }
        break;
    case V2_OP_LINEF:
        written |= V2_M68K_REG_D(0); /* DOS calls return their result in D0 */
        break;
    default:
        break;
    }
    forget_written(t, written);
    if (!stack_handled && (insn->regs_written & V2_M68K_REG_SP) != 0) {
        stack_reset(t);
    }
}

/* ---------------------------------------------------------------------------------------------
 * Queuing control flow targets
 */

static void mark_target(module *m, uint32_t address, work_kind kind)
{
    uint16_t *at = attr_ref(m, address);

    *at |= ATTR_LABEL;
    switch (kind) {
    case WORK_CALL:
        *at |= ATTR_FUNC;
        break;
    case WORK_ENTRY:
    case WORK_POINTER:
        *at |= ATTR_FUNC | ATTR_ENTRY;
        break;
    case WORK_TABLE:
        *at |= ATTR_ENTRY;
        break;
    default:
        break;
    }
}

static xref_kind xref_of(work_kind kind)
{
    switch (kind) {
    case WORK_CALL:
        return XREF_CALL;
    case WORK_JUMP:
        return XREF_JUMP;
    case WORK_BRANCH:
        return XREF_BRANCH;
    case WORK_TABLE:
        return XREF_TABLE;
    case WORK_POINTER:
        return XREF_POINTER;
    default:
        return XREF_ADDRESS;
    }
}

/*
 * Queues a code address. from is the referencing address (0 for none).
 * Targets outside the module's text and data are reported, not followed.
 */
static void queue(context *c, uint32_t address, uint32_t from, work_kind kind, unsigned confidence)
{
    module *m = c->m;

    address &= V2_M68K_ADDRESS_MASK;
    if (!in_image(m, address, 2) || (address & 1u) != 0) {
        event *e;

        if (from == 0) {
            return;
        }
        e = event_add(c->a, EV_EXTERNAL, c->index, from);
        if (e != NULL) {
            e->address = address;
            e->access = V2_ACC_NONE;
            e->confidence = (uint8_t)confidence;
            snprintf(e->text, sizeof e->text, "%s to ",
                     kind == WORK_CALL ? "call" : (kind == WORK_TABLE ? "table entry" : "jump"));
            describe_external(c->a, m, address, e->text + strlen(e->text),
                              sizeof e->text - strlen(e->text));
        }
        return;
    }
    if (from != 0) {
        xref_add(m, from, address, xref_of(kind));
    }
    mark_target(m, address, kind);
    if ((*attr_ref(m, address) & ATTR_INSN) == 0) {
        work_push(&c->lists[confidence < CONF_LEVELS ? confidence : CONF_POINTER], address, kind);
    }
}

/* ---------------------------------------------------------------------------------------------
 * Operands: data references, I/O accesses, vector writes
 */

static bool write_value(const tracker *t, const v2_m68k_insn *insn, unsigned operand,
                        uint32_t *value)
{
    if (operand != 1 || insn->operand_count != 2) {
        return false;
    }
    switch (insn->mnemonic) {
    case V2_OP_MOVE:
    case V2_OP_ORI:
    case V2_OP_ANDI:
    case V2_OP_EORI:
    case V2_OP_ADDI:
    case V2_OP_SUBI:
    case V2_OP_OR:
    case V2_OP_AND:
    case V2_OP_EOR:
    case V2_OP_ADD:
    case V2_OP_SUB:
    case V2_OP_ADDQ:
    case V2_OP_SUBQ:
    case V2_OP_BSET:
    case V2_OP_BCLR:
    case V2_OP_BCHG:
        return source_value(t, &insn->op[0], access_size(insn), value);
    default:
        return false;
    }
}

static void record_vector_write(context *c, const v2_m68k_insn *insn, uint32_t address, bool known,
                                uint32_t value)
{
    event *e = event_add(c->a, EV_VECTOR, c->index, insn->pc);
    const unsigned vector = address < 0x400 ? address / 4 : (address - 0x400) / 4;

    if (e == NULL) {
        return;
    }
    e->address = address;
    e->number = (int32_t)vector;
    e->value = value & V2_M68K_ADDRESS_MASK;
    e->value_known = known;
    e->confidence = (uint8_t)c->confidence;
    if (address < 0x400) {
        const char *name = v2_vector_name(vector);

        snprintf(e->text, sizeof e->text, "vector $%02X %s", vector, name != NULL ? name : "");
    } else {
        const char *name = v2_iocs_name(vector);

        snprintf(e->text, sizeof e->text, "IOCS table $%02X %s", vector, name != NULL ? name : "");
    }
    if (known && in_text(c->m, e->value)) {
        queue(c, e->value, insn->pc, WORK_ENTRY, c->confidence);
    }
}

static void process_memory_operand(context *c, const v2_m68k_insn *insn, unsigned operand,
                                   uint32_t address)
{
    module *m = c->m;
    const v2_m68k_operand *o = &insn->op[operand];
    const unsigned access = o->access;
    uint32_t value = 0;
    const bool known = (access & V2_ACC_WRITE) != 0 && write_value(&c->t, insn, operand, &value);

    if (address == m->end && access == V2_ACC_NONE) {
        return; /* end of the module's memory, typically an initial stack pointer */
    }
    if (module_contains(m, address)) {
        const xref_kind kind = access == V2_ACC_NONE
                                   ? XREF_ADDRESS
                                   : ((access & V2_ACC_WRITE) ? XREF_WRITE : XREF_READ);
        uint16_t *at = attr_ref(m, address);

        xref_add(m, insn->pc, address, kind);
        *at |= ATTR_LABEL;
        if (access != V2_ACC_NONE) {
            *at |= ATTR_DATA;
        }
        return;
    }
    if (v2_io_is_hardware(address) || address < 0x2000) {
        event *e = event_add(c->a, EV_HARDWARE, c->index, insn->pc);

        if (e != NULL) {
            e->address = address;
            e->access = (uint8_t)access;
            e->size = (uint8_t)access_size(insn);
            e->mnemonic = insn->mnemonic;
            e->value = value;
            e->value_known = known;
            e->confidence = (uint8_t)c->confidence;
        }
        if ((access & V2_ACC_WRITE) != 0 && address < 0x800 && (address & 3u) == 0 &&
            access_size(insn) == 4) {
            record_vector_write(c, insn, address, known, value);
        }
        return;
    }
    {
        event *e = event_add(c->a, EV_EXTERNAL, c->index, insn->pc);

        if (e != NULL) {
            e->address = address;
            e->access = (uint8_t)access;
            e->size = (uint8_t)access_size(insn);
            e->mnemonic = insn->mnemonic;
            e->value = value;
            e->value_known = known;
            e->confidence = (uint8_t)c->confidence;
            describe_external(c->a, m, address, e->text, sizeof e->text);
        }
    }
}

static bool is_flow_operand(const v2_m68k_insn *insn)
{
    return insn->mnemonic == V2_OP_JMP || insn->mnemonic == V2_OP_JSR;
}

/* Long immediates that are addresses of the module: labels, and maybe stored code pointers. */
static void process_immediate(context *c, const v2_m68k_insn *insn)
{
    module *m = c->m;
    const v2_m68k_operand *src = &insn->op[0];
    uint32_t value;
    bool address_like;

    if (insn->operand_count != 2 || src->mode != V2_AM_IMM || insn->size != V2_SIZE_L) {
        return;
    }
    if (insn->mnemonic != V2_OP_MOVE && insn->mnemonic != V2_OP_MOVEA &&
        insn->mnemonic != V2_OP_CMPA && insn->mnemonic != V2_OP_CMPI &&
        insn->mnemonic != V2_OP_CMP) {
        return;
    }
    value = src->value & V2_M68K_ADDRESS_MASK;
    if (m->exe.format == V2_EXE_X) {
        address_like = (attr_at(m, insn->pc + src->ext) & ATTR_RELOC) != 0;
    } else {
        address_like = src->value == value && module_contains(m, value);
    }
    if (!address_like || !module_contains(m, value)) {
        return;
    }
    xref_add(m, insn->pc, value, XREF_ADDRESS);
    *attr_ref(m, value) |= ATTR_LABEL;
    /* A code address stored to memory is a candidate code pointer (handlers, hooks). */
    if (insn->mnemonic == V2_OP_MOVE && insn->op[1].mode != V2_AM_DN && in_text(m, value) &&
        (value & 1u) == 0 && (attr_at(m, value) & ATTR_INSN) == 0) {
        work_push(&c->lists[CONF_POINTER], value, WORK_POINTER);
    }
}

static void process_operands(context *c, const v2_m68k_insn *insn, const window_entry *w)
{
    for (unsigned i = 0; i < insn->operand_count; ++i) {
        if (!w->ea_known[i] || (is_flow_operand(insn) && i == 0)) {
            continue;
        }
        process_memory_operand(c, insn, i, w->ea[i]);
    }
    process_immediate(c, insn);
}

/* ---------------------------------------------------------------------------------------------
 * System calls
 */

static bool read_string(const module *m, uint32_t address, char *out, size_t capacity)
{
    size_t n = 0;

    if (!module_contains(m, address)) {
        return false;
    }
    while (address + n < m->data_end && n + 1 < capacity) {
        const uint8_t ch = m->image[address - m->base + n];

        if (ch == 0) {
            break;
        }
        out[n++] = (ch >= 0x20 && ch < 0x7F) ? (char)ch : '?';
    }
    out[n] = '\0';
    return n > 0;
}

/* Copies a fully built event into the list (event_add may move the list). */
static void event_store(analysis *a, const event *source)
{
    event *e = event_add(a, (event_kind)source->kind, source->module, source->pc);

    if (e != NULL) {
        *e = *source;
    }
}

static void event_init(event *e, const context *c, event_kind kind, uint32_t pc)
{
    memset(e, 0, sizeof *e);
    e->kind = (uint8_t)kind;
    e->module = (uint8_t)c->index;
    e->pc = pc;
    e->number = -1;
    e->confidence = (uint8_t)c->confidence;
}

static void process_iocs(context *c, const v2_m68k_insn *insn)
{
    const tracker *t = &c->t;
    static const unsigned arg_regs[EVENT_ARGS] = {1, 2, 3, 9}; /* d1 d2 d3 a1 */
    event e;
    uint32_t value;

    event_init(&e, c, EV_IOCS, insn->pc);
    if (reg_value(t, 0, 1, &value)) {
        e.number = (int32_t)(value & 0xFF);
    }
    for (unsigned i = 0; i < EVENT_ARGS; ++i) {
        if (reg_value(t, arg_regs[i], i == 3 ? 4u : 2u, &value)) {
            e.args[i] = value;
            e.args_known |= (uint8_t)(1u << i);
        }
    }
    event_store(c->a, &e);

    switch (e.number) {
    case 0x6A: /* _OPMINTST */
    case 0x6B: /* _TIMERDST */
    case 0x6C: /* _VDISPST */
    case 0x6D: /* _CRTCRAS */
    case 0x6E: /* _HSYNCST */
    case 0x6F: /* _PRNINTST */
    case 0x80: /* _B_INTVCS */
        if ((e.args_known & 8u) != 0) {
            const uint32_t handler = e.args[3] & V2_M68K_ADDRESS_MASK;
            event v;

            event_init(&v, c, EV_VECTOR, insn->pc);
            v.value = handler;
            v.value_known = true;
            if (e.number == 0x80 && (e.args_known & 1u)) {
                v.number = (int32_t)(e.args[0] & 0xFF);
            }
            snprintf(v.text, sizeof v.text, "IOCS %s%s", v2_iocs_name((unsigned)e.number),
                     handler == 0 ? " (handler removed)" : "");
            event_store(c->a, &v);
            if (handler != 0 && in_text(c->m, handler)) {
                queue(c, handler, insn->pc, WORK_ENTRY, c->confidence);
            }
        }
        break;
    default:
        break;
    }
}

/* Entry i of the stack model counted from the top: its value if known, and its size. */
static bool stack_entry_at(const tracker *t, unsigned i, uint32_t *value, unsigned *size)
{
    const stack_entry *s;

    if (i >= t->depth) {
        return false;
    }
    s = &t->stack[t->depth - 1 - i];
    *size = s->size;
    *value = s->value;
    return s->known;
}

/* DOS calls whose first stack argument (at (sp)) is a file name or a string. */
static bool dos_takes_name(unsigned number)
{
    switch (number) {
    case 0x09: /* _PRINT */
    case 0x39: /* _MKDIR */
    case 0x3A: /* _RMDIR */
    case 0x3B: /* _CHDIR */
    case 0x3C: /* _CREATE */
    case 0x3D: /* _OPEN */
    case 0x41: /* _DELETE */
    case 0x43: /* _CHMOD */
    case 0x5B: /* _NEWFILE */
        return true;
    default:
        return false;
    }
}

/*
 * DOS call: the arguments are the values pushed just before, from the top of
 * the stack; args[i] holds the i-th pushed value counted from the top, and
 * size[i] its size (recorded in the event text when useful).
 */
static bool process_dos(context *c, const v2_m68k_insn *insn)
{
    const tracker *t = &c->t;
    const unsigned number = insn->opcode & 0xFF;
    unsigned sizes[EVENT_ARGS] = {0};
    event e;

    event_init(&e, c, EV_DOS, insn->pc);
    e.number = (int32_t)number;
    for (unsigned i = 0; i < EVENT_ARGS; ++i) {
        uint32_t value;

        if (stack_entry_at(t, i, &value, &sizes[i])) {
            e.args[i] = value;
            e.args_known |= (uint8_t)(1u << i);
        }
    }
    if (dos_takes_name(number) && (e.args_known & 1u) && sizes[0] == 4) {
        read_string(c->m, e.args[0] & V2_M68K_ADDRESS_MASK, e.text, sizeof e.text);
    } else if (number == 0x4B && (e.args_known & 2u) && sizes[0] == 2 && sizes[1] == 4) {
        /* _EXEC: mode word, then the file name. */
        read_string(c->m, e.args[1] & V2_M68K_ADDRESS_MASK, e.text, sizeof e.text);
    }
    event_store(c->a, &e);

    if (number == 0x25 && (e.args_known & 3u) == 3u && sizes[0] == 2 && sizes[1] == 4) {
        /* _INTVCS: vector number word, then the handler address. */
        const uint32_t handler = e.args[1] & V2_M68K_ADDRESS_MASK;
        event v;

        event_init(&v, c, EV_VECTOR, insn->pc);
        v.number = (int32_t)(e.args[0] & 0xFFFF);
        v.value = handler;
        v.value_known = true;
        snprintf(v.text, sizeof v.text, "DOS _INTVCS");
        event_store(c->a, &v);
        if (in_text(c->m, handler)) {
            queue(c, handler, insn->pc, WORK_ENTRY, c->confidence);
        }
    }
    return !v2_dos_no_return(number);
}

static void process_trap(context *c, const v2_m68k_insn *insn)
{
    const tracker *t = &c->t;
    event *e = event_add(c->a, EV_TRAP, c->index, insn->pc);
    static const unsigned arg_regs[EVENT_ARGS] = {0, 1, 2, 8}; /* d0 d1 d2 a0 */
    uint32_t value;

    if (e == NULL) {
        return;
    }
    e->confidence = (uint8_t)c->confidence;
    e->number = (int32_t)insn->op[0].value;
    for (unsigned i = 0; i < EVENT_ARGS; ++i) {
        if (reg_value(t, arg_regs[i], i == 3 ? 4u : 2u, &value)) {
            e->args[i] = value;
            e->args_known |= (uint8_t)(1u << i);
        }
    }
}

/* ---------------------------------------------------------------------------------------------
 * Jump tables
 */

static const window_entry *window_writer(const context *c, unsigned reg_index)
{
    for (unsigned i = c->window_count; i-- > 0;) {
        if (c->window[i].insn.regs_written & (1u << reg_index)) {
            return &c->window[i];
        }
    }
    return NULL;
}

/* Number of valid indexes from a "cmp #n,Dx / bcc" check on the index register, or 0. */
static unsigned table_bound(const context *c, unsigned index_reg)
{
    for (unsigned i = c->window_count; i-- > 1;) {
        const v2_m68k_insn *branch = &c->window[i].insn;
        const v2_m68k_insn *cmp = &c->window[i - 1].insn;
        uint32_t limit;

        if (branch->mnemonic != V2_OP_BCC) {
            continue;
        }
        if ((cmp->mnemonic != V2_OP_CMP && cmp->mnemonic != V2_OP_CMPI) ||
            cmp->op[0].mode != V2_AM_IMM || cmp->op[1].mode != V2_AM_DN ||
            cmp->op[1].reg != index_reg) {
            return 0;
        }
        limit = cmp->op[0].value;
        if (limit >= MAX_TABLE_ENTRIES) {
            return 0;
        }
        switch (branch->cond) {
        case 2:  /* bhi: out of range when above the limit */
        case 14: /* bgt */
            return limit + 1;
        case 4:  /* bcc (bhs): out of range when at or above */
        case 12: /* bge */
            return limit;
        case 3:  /* bls: in range when at or below (branch to the table code) */
        case 15: /* ble */
            return limit + 1;
        case 5:  /* bcs (blo): in range when below */
        case 13: /* blt */
            return limit;
        default:
            return 0;
        }
    }
    return 0;
}

static void table_list_add(table_list *list, uint32_t base, uint32_t end, unsigned count,
                           bool guessed)
{
    if (list->count == list->capacity) {
        const size_t capacity = list->capacity ? list->capacity * 2 : 64;
        table_record *grown = realloc(list->items, capacity * sizeof *grown);

        if (grown == NULL) {
            return;
        }
        list->items = grown;
        list->capacity = capacity;
    }
    list->items[list->count].base = base;
    list->items[list->count].end = end;
    list->items[list->count].count = (uint16_t)count;
    list->items[list->count].guessed = guessed;
    ++list->count;
}

/* Number of entries recorded for the table at base, or 0. */
static unsigned table_list_size(const table_list *list, uint32_t base)
{
    if (list == NULL) {
        return 0;
    }
    for (size_t i = 0; i < list->count; ++i) {
        if (list->items[i].base == base) {
            return list->items[i].count;
        }
    }
    return 0;
}

/* Number of entries of a table whose size a previous pass confirmed, or 0. */
static unsigned confirmed_size(const context *c, uint32_t base)
{
    return table_list_size(c->confirmed, base);
}

/*
 * How the number of entries of a table is known: from a bound check on the
 * index before the jump, from the layout (a previous pass found the table
 * followed at once by another object), or not at all.
 */
typedef enum bound_kind { BOUND_CHECK, BOUND_LAYOUT, BOUND_NONE } bound_kind;

typedef struct table_bound_info {
    unsigned limit; /* entries to read at most */
    bound_kind kind;
} table_bound_info;

static table_bound_info table_limit(const context *c, uint32_t base, unsigned checked)
{
    table_bound_info b;
    const unsigned confirmed = checked == 0 ? confirmed_size(c, base) : 0;

    if (checked != 0) {
        b.limit = checked;
        b.kind = BOUND_CHECK;
    } else if (confirmed != 0) {
        b.limit = confirmed;
        b.kind = BOUND_LAYOUT;
    } else {
        b.limit = MAX_TABLE_ENTRIES;
        b.kind = BOUND_NONE;
    }
    return b;
}

static unsigned table_level(const context *c, const table_bound_info *b)
{
    return b->kind == BOUND_NONE ? guessed_level(c) : c->confidence;
}

static void record_table(context *c, const v2_m68k_insn *insn, uint32_t base, unsigned count,
                         unsigned entry_size, const char *kind, const table_bound_info *b)
{
    static const char *const how[] = {" (bound checked)", " (size confirmed by layout)",
                                      " (size guessed)"};
    event *e;

    if (count > 0) {
        table_list_add(&c->tables, base, base + count * entry_size, count, b->kind == BOUND_NONE);
    }
    e = event_add(c->a, EV_TABLE, c->index, insn->pc);
    if (e != NULL) {
        e->address = base;
        e->number = (int32_t)count;
        e->confidence = (uint8_t)table_level(c, b);
        snprintf(e->text, sizeof e->text, "%s, %u entr%s%s", kind, count, count == 1 ? "y" : "ies",
                 how[b->kind]);
    }
}

static bool table_slot_free(const module *m, uint32_t address, unsigned size, uint32_t base)
{
    if (!in_image(m, address, size)) {
        return false;
    }
    for (unsigned k = 0; k < size; ++k) {
        const uint16_t at = m->attr[address + k - m->base];

        if ((at & ATTR_CODE) != 0) {
            return false;
        }
        if (address + k != base && (at & ATTR_LABEL) != 0) {
            return false; /* another object starts here */
        }
    }
    return true;
}

static void mark_table_bytes(module *m, uint32_t address, unsigned size)
{
    for (unsigned k = 0; k < size; ++k) {
        m->attr[address + k - m->base] |= ATTR_TABLE | ATTR_DATA;
    }
}

/* Long pointers at base. */
static void read_pointer_table(context *c, const v2_m68k_insn *insn, uint32_t base, unsigned bound,
                               bool call)
{
    module *m = c->m;
    const table_bound_info b = table_limit(c, base, bound);
    const unsigned confidence = table_level(c, &b);
    unsigned count = 0;

    for (; count < b.limit; ++count) {
        const uint32_t slot = base + count * 4;
        uint32_t target;

        if (!table_slot_free(m, slot, 4, base)) {
            break;
        }
        target = v2_read_be32(m->image + (slot - m->base));
        if (target > V2_M68K_ADDRESS_MASK || !in_text(m, target) || (target & 1u) != 0) {
            break;
        }
        mark_table_bytes(m, slot, 4);
        *attr_ref(m, slot) |= ATTR_POINTER;
        xref_add(m, slot, target, XREF_POINTER);
        queue(c, target, slot, call ? WORK_ENTRY : WORK_TABLE, confidence);
    }
    if (count > 0) {
        *attr_ref(m, base) |= ATTR_LABEL;
        xref_add(m, insn->pc, base, XREF_ADDRESS);
    }
    record_table(c, insn, base, count, 4, "pointer table", &b);
}

/* Word offsets at table, added to base. */
static void read_offset_table(context *c, const v2_m68k_insn *insn, uint32_t table, uint32_t base,
                              unsigned bound)
{
    module *m = c->m;
    const table_bound_info b = table_limit(c, table, bound);
    const unsigned confidence = table_level(c, &b);
    unsigned count = 0;

    for (; count < b.limit; ++count) {
        const uint32_t slot = table + count * 2;
        uint32_t target;

        if (!table_slot_free(m, slot, 2, table)) {
            break;
        }
        target = (base + (uint32_t)(int32_t)(int16_t)v2_read_be16(m->image + (slot - m->base))) &
                 V2_M68K_ADDRESS_MASK;
        if (!in_text(m, target) || (target & 1u) != 0) {
            break;
        }
        mark_table_bytes(m, slot, 2);
        xref_add(m, slot, target, XREF_TABLE);
        queue(c, target, slot, WORK_TABLE, confidence);
    }
    if (count > 0) {
        *attr_ref(m, table) |= ATTR_LABEL;
    }
    record_table(c, insn, table, count, 2, "offset table", &b);
}

/* Jump into a table of branch instructions at base. */
static void read_branch_table(context *c, const v2_m68k_insn *insn, uint32_t base, unsigned bound)
{
    module *m = c->m;
    const table_bound_info b = table_limit(c, base, bound);
    unsigned count = 0;
    unsigned stride = 0;

    for (; count < b.limit; ++count) {
        const uint32_t slot = base + count * stride;
        v2_m68k_insn entry;
        uint16_t at;

        if (!in_image(m, slot, 2)) {
            break;
        }
        at = attr_at(m, slot);
        if ((at & ATTR_CODE) != 0 && (at & ATTR_INSN) == 0) {
            break;
        }
        if (count > 0 && (at & ATTR_LABEL) != 0 && (at & ATTR_TABLE) == 0) {
            break; /* something else starts here */
        }
        if (!v2_m68k_decode(m->image + (slot - m->base), m->data_end - slot, slot, &entry) ||
            entry.flow != V2_FLOW_JUMP) {
            break;
        }
        if (stride == 0) {
            stride = entry.length;
        } else if (entry.length != stride) {
            break;
        }
        *attr_ref(m, slot) |= ATTR_TABLE;
        queue(c, slot, insn->pc, WORK_TABLE, table_level(c, &b));
    }
    record_table(c, insn, base, count, stride, "branch table", &b);
}

static void unresolved(context *c, const v2_m68k_insn *insn, const char *why)
{
    event *e = event_add(c->a, EV_INDIRECT, c->index, insn->pc);

    if (e != NULL) {
        e->confidence = (uint8_t)c->confidence;
        e->mnemonic = insn->mnemonic;
        snprintf(e->text, sizeof e->text, "%s", why);
    }
}

/* Indexed jump or call: base is the table address, xn the index register. */
static void resolve_indexed(context *c, const v2_m68k_insn *insn, uint32_t base, unsigned xn,
                            bool call)
{
    const window_entry *w = window_writer(c, xn);
    const unsigned bound = xn < 8 ? table_bound(c, xn) : 0;

    /* move.w table(pc,xn.w),xn ; jmp base(pc,xn.w) */
    if (w != NULL && w->insn.mnemonic == V2_OP_MOVE && w->insn.size == V2_SIZE_W &&
        w->insn.op[1].mode == V2_AM_DN && w->insn.op[1].reg == xn &&
        (w->insn.op[0].mode == V2_AM_PC_INDEX || w->insn.op[0].mode == V2_AM_AN_INDEX) &&
        w->ea_known[0]) {
        read_offset_table(c, insn, w->ea[0], base, bound);
        return;
    }
    (void)call;
    read_branch_table(c, insn, base, bound);
}

static void resolve_indirect(context *c, const v2_m68k_insn *insn, const window_entry *self)
{
    const v2_m68k_operand *o = &insn->op[0];
    const bool call = insn->flow == V2_FLOW_CALL_INDIRECT;
    const work_kind kind = call ? WORK_CALL : WORK_JUMP;
    uint32_t value;

    switch (o->mode) {
    case V2_AM_AN_IND: {
        const window_entry *w;
        const reg *r = &c->t.r[8u + o->reg];

        if (reg_value(&c->t, 8u + o->reg, 4, &value)) {
            queue(c, value, insn->pc, kind, c->confidence);
            return;
        }
        if (r->kind == REG_FROM_TABLE) {
            /* movea.l #table,a0 ; adda.w d0,a0 ; movea.l (a0),a1 ; jsr (a1) */
            read_pointer_table(c, insn, r->value, r->index < 8 ? table_bound(c, r->index) : 0,
                               call);
            return;
        }
        if (r->kind == REG_INDEXED) {
            /* lea table(pc),a0 ; adda.w d0,a0 ; jmp (a0): a table of branches */
            read_branch_table(c, insn, r->value, r->index < 8 ? table_bound(c, r->index) : 0);
            return;
        }
        w = window_writer(c, 8u + o->reg);
        /* movea.l table(am,xn),an ; jmp (an) */
        if (w != NULL && w->insn.mnemonic == V2_OP_MOVEA && w->insn.size == V2_SIZE_L &&
            (w->insn.op[0].mode == V2_AM_AN_INDEX || w->insn.op[0].mode == V2_AM_PC_INDEX) &&
            w->ea_known[0]) {
            const unsigned xn = w->insn.op[0].index;

            read_pointer_table(c, insn, w->ea[0], xn < 8 ? table_bound(c, xn) : 0, call);
            return;
        }
        if (w != NULL && w->insn.mnemonic == V2_OP_MOVEA && w->ea_known[0] &&
            module_contains(c->m, w->ea[0])) {
            char text[EVENT_TEXT_CAPACITY];

            snprintf(text, sizeof text, "through the pointer at $%06X", (unsigned)w->ea[0]);
            unresolved(c, insn, text);
            return;
        }
        unresolved(c, insn, "through a register");
        return;
    }
    case V2_AM_AN_DISP: {
        const reg *r = &c->t.r[8u + o->reg];

        if (self->ea_known[0]) {
            queue(c, self->ea[0], insn->pc, kind, c->confidence);
            return;
        }
        if (r->known == 0 && r->kind == REG_INDEXED) {
            read_branch_table(c, insn, r->value + (uint32_t)o->disp,
                              r->index < 8 ? table_bound(c, r->index) : 0);
            return;
        }
        unresolved(c, insn, "through a register with displacement");
        return;
    }
    case V2_AM_AN_INDEX:
    case V2_AM_PC_INDEX:
        if (self->ea_known[0]) {
            resolve_indexed(c, insn, self->ea[0], o->index, call);
            return;
        }
        unresolved(c, insn, "indexed, unknown base");
        return;
    default:
        unresolved(c, insn, "unsupported addressing mode");
        return;
    }
}

/* ---------------------------------------------------------------------------------------------
 * Tracing
 */

static void window_push(context *c, const window_entry *w)
{
    if (c->window_count == WINDOW) {
        memmove(&c->window[0], &c->window[1], (WINDOW - 1) * sizeof c->window[0]);
        --c->window_count;
    }
    c->window[c->window_count++] = *w;
}

static void record_simple(context *c, event_kind kind, const v2_m68k_insn *insn, const char *text)
{
    event *e = event_add(c->a, kind, c->index, insn->pc);

    if (e != NULL) {
        e->confidence = (uint8_t)c->confidence;
        e->mnemonic = insn->mnemonic;
        if (text != NULL) {
            snprintf(e->text, sizeof e->text, "%s", text);
        } else {
            v2_m68k_format(insn, e->text, sizeof e->text, NULL, NULL);
        }
    }
}

static void trace(context *c, uint32_t start, unsigned confidence)
{
    module *m = c->m;
    uint32_t pc = start;

    tracker_reset(&c->t);
    c->window_count = 0;
    c->confidence = confidence;

    for (;;) {
        window_entry w;
        v2_m68k_insn *insn = &w.insn;
        uint16_t at;
        bool proceed = true;
        bool overlap = false;

        if (!in_image(m, pc, 2) || (pc & 1u) != 0) {
            break;
        }
        at = m->attr[pc - m->base];
        if (at & ATTR_INSN) {
            break;
        }
        if (at & ATTR_CODE) {
            event *e = event_add(c->a, EV_CONFLICT, c->index, pc);

            if (e != NULL) {
                e->confidence = (uint8_t)confidence;
            }
            break;
        }
        if (is_hinted_data(c, pc)) {
            break;
        }
        if (!v2_m68k_decode(m->image + (pc - m->base), m->data_end - pc, pc, insn)) {
            event *e = event_add(c->a, EV_INVALID, c->index, pc);

            m->attr[pc - m->base] |= ATTR_INVALID;
            if (e != NULL) {
                e->confidence = (uint8_t)confidence;
                e->number = insn->opcode;
            }
            break;
        }
        for (unsigned k = 1; k < insn->length; ++k) {
            if (m->attr[pc + k - m->base] & ATTR_CODE) {
                overlap = true;
            }
        }
        if (overlap) {
            event *e = event_add(c->a, EV_CONFLICT, c->index, pc);

            if (e != NULL) {
                e->confidence = (uint8_t)confidence;
            }
            break;
        }
        for (unsigned k = 0; k < insn->length; ++k) {
            m->attr[pc + k - m->base] |= ATTR_CODE |
                                         (confidence != CONF_PROVEN ? ATTR_PROBABLE : 0) |
                                         (confidence == CONF_POINTER ? ATTR_GUESSED : 0);
        }
        m->attr[pc - m->base] |= ATTR_INSN;
        ++m->insns[confidence];
        c->changed = true;

        for (unsigned i = 0; i < 2; ++i) {
            w.ea_known[i] =
                i < insn->operand_count && resolve_ea(&c->t, insn, &insn->op[i], &w.ea[i]);
        }
        process_operands(c, insn, &w);
        if (insn->privileged) {
            record_simple(c, EV_PRIVILEGED, insn, NULL);
        }
        if (insn->noncanonical) {
            record_simple(c, EV_NONCANONICAL, insn, NULL);
        }

        switch (insn->flow) {
        case V2_FLOW_JUMP:
            queue(c, insn->target, pc, WORK_JUMP, confidence);
            proceed = false;
            break;
        case V2_FLOW_BRANCH:
            queue(c, insn->target, pc, WORK_BRANCH, confidence);
            break;
        case V2_FLOW_CALL:
            queue(c, insn->target, pc, WORK_CALL, confidence);
            if (is_noreturn(c, insn->target)) {
                proceed = false;
            }
            break;
        case V2_FLOW_JUMP_INDIRECT:
            resolve_indirect(c, insn, &w);
            proceed = false;
            break;
        case V2_FLOW_CALL_INDIRECT:
            resolve_indirect(c, insn, &w);
            break;
        case V2_FLOW_RETURN:
        case V2_FLOW_STOP:
            proceed = false;
            break;
        case V2_FLOW_TRAP:
            if (insn->op[0].value == 15) {
                process_iocs(c, insn);
            } else {
                process_trap(c, insn);
            }
            break;
        case V2_FLOW_LINE_F:
            if ((insn->opcode & 0xFF00) == 0xFF00) {
                proceed = process_dos(c, insn);
            } else {
                record_simple(c, EV_LINE_A, insn, "line F opcode other than a DOS call");
                proceed = false;
            }
            break;
        case V2_FLOW_LINE_A:
            record_simple(c, EV_LINE_A, insn, "line A opcode");
            proceed = false;
            break;
        default:
            break;
        }
        track(c, insn);
        window_push(c, &w);
        if (!proceed) {
            break;
        }
        pc += insn->length;
    }
}

/* ---------------------------------------------------------------------------------------------
 * Heuristics
 */

/*
 * Checks that bytes at address look like the start of real code: a run of
 * valid instructions that ends with its own return or jump, without touching
 * bytes known as data or code. Running into known code is rejected: data
 * placed just before a routine (strings, tables) does that.
 */
static bool plausible_code(const context *c, uint32_t address)
{
    const module *m = c->m;
    uint32_t pc = address;

    for (unsigned count = 0; count < PLAUSIBLE_RUN; ++count) {
        v2_m68k_insn insn;
        uint16_t at;

        if (!in_text(m, pc) || (pc & 1u) != 0) {
            return false;
        }
        at = m->attr[pc - m->base];
        if (at & ATTR_INSN) {
            return false;
        }
        if ((at & (ATTR_CODE | ATTR_DATA | ATTR_TABLE | ATTR_INVALID)) != 0 ||
            is_hinted_data(c, pc)) {
            return false;
        }
        if (!v2_m68k_decode(m->image + (pc - m->base), m->data_end - pc, pc, &insn) ||
            insn.noncanonical || insn.opcode == 0x0000 || insn.flow == V2_FLOW_LINE_A ||
            insn.flow == V2_FLOW_LINE_F) {
            return false;
        }
        for (unsigned k = 1; k < insn.length; ++k) {
            if ((m->attr[pc + k - m->base] & (ATTR_CODE | ATTR_DATA | ATTR_TABLE)) != 0) {
                return false;
            }
        }
        switch (insn.flow) {
        case V2_FLOW_RETURN:
        case V2_FLOW_JUMP:
        case V2_FLOW_JUMP_INDIRECT:
            return true;
        case V2_FLOW_INVALID:
        case V2_FLOW_STOP:
            return false;
        default:
            break;
        }
        if (insn.has_target) {
            const uint16_t target = attr_at(m, insn.target);

            /* Branch out of the text, or into the middle of an instruction. */
            if (!in_text(m, insn.target) ||
                ((target & ATTR_CODE) != 0 && (target & ATTR_INSN) == 0)) {
                return false;
            }
        }
        pc += insn.length;
    }
    /* No return or jump within the run: more likely data that happens to decode. */
    return false;
}

/* A long at p that points to an instruction start of the text (or 0 if p is out of range). */
static bool points_to_code(const module *m, uint32_t p)
{
    uint32_t value;

    if (p < m->base || p + 4 > m->data_end) {
        return false;
    }
    value = v2_read_be32(m->image + (p - m->base));
    return in_text(m, value) && (value & 1u) == 0 && (m->attr[value - m->base] & ATTR_INSN) != 0;
}

/*
 * Longs in the image that hold addresses of the module's text. In .X programs
 * the relocation table tells which longs are addresses. In .Z programs a long
 * is taken as a code pointer when it points to a known routine start, or when
 * a neighbouring long points to known code too (a table of pointers); a value
 * that merely falls on some instruction is too often a coincidence.
 */
static void scan_pointers(context *c)
{
    module *m = c->m;

    for (uint32_t p = m->base; p + 4 <= m->data_end; p += 2) {
        const uint16_t at = m->attr[p - m->base];
        uint32_t value;
        bool pointer;

        if ((at & (ATTR_CODE | ATTR_POINTER)) != 0 || (m->attr[p + 2 - m->base] & ATTR_CODE)) {
            continue;
        }
        value = v2_read_be32(m->image + (p - m->base));
        if (m->exe.format == V2_EXE_X) {
            pointer = (at & ATTR_RELOC) != 0;
        } else {
            pointer = false;
            if (in_text(m, value) && (value & 1u) == 0) {
                const uint16_t target = m->attr[value - m->base];
                const bool routine = (target & ATTR_INSN) && (target & (ATTR_FUNC | ATTR_ENTRY));

                pointer = routine || points_to_code(m, p - 4) || points_to_code(m, p + 4);
            }
        }
        if (!pointer || !module_contains(m, value)) {
            continue;
        }
        if (in_text(m, value) && (value & 1u) == 0) {
            const uint16_t target = m->attr[value - m->base];

            if ((target & ATTR_INSN) == 0 && (target & (ATTR_CODE | ATTR_DATA)) != 0) {
                continue;
            }
            if ((target & ATTR_INSN) == 0 && !plausible_code(c, value)) {
                if (m->exe.format == V2_EXE_X) {
                    *attr_ref(m, p) |= ATTR_POINTER;
                    xref_add(m, p, value, XREF_POINTER);
                    *attr_ref(m, value) |= ATTR_LABEL;
                }
                continue;
            }
            *attr_ref(m, p) |= ATTR_POINTER;
            xref_add(m, p, value, XREF_POINTER);
            if ((target & ATTR_INSN) == 0) {
                *attr_ref(m, value) |= ATTR_LABEL | ATTR_FUNC | ATTR_ENTRY;
                work_push(&c->lists[CONF_POINTER], value, WORK_POINTER);
            } else {
                *attr_ref(m, value) |= ATTR_LABEL;
            }
        } else if (m->exe.format == V2_EXE_X) {
            *attr_ref(m, p) |= ATTR_POINTER;
            xref_add(m, p, value, XREF_POINTER);
            *attr_ref(m, value) |= ATTR_LABEL;
        }
        p += 2;
    }
}

/* Traces pending addresses, always the most certain ones first. */
static void drain(context *c)
{
    for (;;) {
        unsigned level = 0;
        work w;

        while (level < CONF_LEVELS && c->lists[level].count == 0) {
            ++level;
        }
        if (level == CONF_LEVELS) {
            break;
        }
        w = c->lists[level].items[--c->lists[level].count];
        if ((attr_at(c->m, w.address) & ATTR_INSN) != 0) {
            continue;
        }
        if (level == CONF_PROVEN) {
            trace(c, w.address, CONF_PROVEN);
        } else if (plausible_code(c, w.address)) {
            *attr_ref(c->m, w.address) |=
                ATTR_LABEL | (w.kind == WORK_POINTER ? ATTR_FUNC | ATTR_ENTRY : 0);
            trace(c, w.address, level);
        }
    }
}

/* Writes to bytes that hold decoded instructions. */
static void find_self_writes(analysis *a, size_t index)
{
    module *m = &a->modules[index];

    for (size_t i = 0; i < m->xref_count; ++i) {
        const xref *x = &m->xrefs[i];

        if (x->kind == XREF_WRITE && (attr_at(m, x->to) & ATTR_CODE) != 0) {
            event *e = event_add(a, EV_SELF_WRITE, index, x->from);

            if (e != NULL) {
                e->address = x->to;
                snprintf(e->text, sizeof e->text, "write to the instruction at $%06X",
                         (unsigned)x->to);
            }
        }
    }
}

/* Text bytes left undecoded, and the runs among them that start like code. */
static void measure_gaps(analysis *a, size_t index)
{
    module *m = &a->modules[index];
    context c;
    uint32_t p = m->base;

    memset(&c, 0, sizeof c);
    c.a = a;
    c.index = index;
    c.m = m;
    m->gap_count = m->gap_bytes = m->code_like_count = m->code_like_bytes = 0;
    while (p < m->text_end) {
        uint32_t q;

        if (m->attr[p - m->base] & ATTR_CODE) {
            ++p;
            continue;
        }
        q = p;
        while (q < m->text_end && (m->attr[q - m->base] & ATTR_CODE) == 0) {
            ++q;
        }
        ++m->gap_count;
        m->gap_bytes += q - p;
        {
            const uint32_t start = (p + 1u) & ~1u;

            if (start < q && plausible_code(&c, start)) {
                const uint32_t size = q - start;
                const unsigned stored =
                    m->code_like_count < MAX_CODE_LIKE ? m->code_like_count : MAX_CODE_LIKE;
                unsigned slot = stored;

                ++m->code_like_count;
                m->code_like_bytes += size;
                /* Keep the largest runs, in decreasing size. */
                while (slot > 0 && m->code_like[slot - 1].size < size) {
                    --slot;
                }
                if (slot < MAX_CODE_LIKE) {
                    for (unsigned k = stored < MAX_CODE_LIKE ? stored : MAX_CODE_LIKE - 1; k > slot;
                         --k) {
                        m->code_like[k] = m->code_like[k - 1];
                    }
                    m->code_like[slot].start = start;
                    m->code_like[slot].size = size;
                }
            }
        }
        p = q;
    }
}

static void count_labels(module *m)
{
    m->functions = 0;
    m->entries = 0;
    for (uint32_t p = m->base; p < m->text_end; ++p) {
        const uint16_t at = m->attr[p - m->base];

        if ((at & ATTR_INSN) && (at & ATTR_FUNC)) {
            ++m->functions;
        }
        if ((at & ATTR_INSN) && (at & ATTR_ENTRY)) {
            ++m->entries;
        }
    }
}

/*
 * True when the bytes right after a guessed table belong to another object:
 * code, a labelled address, a table, or the end of the section. The table
 * then has exactly the entries that were read.
 */
static bool table_end_confirmed(const module *m, const table_record *t)
{
    const uint32_t section_end = t->base < m->text_end ? m->text_end : m->data_end;
    uint16_t at;

    if (t->end >= section_end) {
        return t->end == section_end;
    }
    at = m->attr[t->end - m->base];
    return (at & (ATTR_INSN | ATTR_LABEL | ATTR_TABLE)) != 0;
}

/* Forgets the results of a pass over a module, keeping what the file itself tells. */
static void reset_module(analysis *a, size_t index, size_t first_event)
{
    module *m = &a->modules[index];

    for (uint32_t p = m->base; p < m->end; ++p) {
        m->attr[p - m->base] &= ATTR_RELOC | ATTR_RELOC_WORD;
    }
    m->xref_count = 0;
    memset(m->insns, 0, sizeof m->insns);
    a->event_count = first_event;
}

static void analyze_pass(analysis *a, size_t index, const table_list *confirmed, table_list *tables)
{
    context c;
    module *m = &a->modules[index];
    unsigned rounds = 0;

    memset(&c, 0, sizeof c);
    c.a = a;
    c.index = index;
    c.m = m;
    c.confirmed = confirmed;

    for (size_t i = 0; i < a->hint_count; ++i) {
        const hint *h = &a->hints[i];

        if (h->module != index) {
            continue;
        }
        if (h->kind == HINT_DATA) {
            for (uint32_t p = h->start; p < h->end && module_contains(m, p); ++p) {
                m->attr[p - m->base] |= ATTR_DATA;
            }
        }
    }
    queue(&c, m->entry, 0, WORK_ENTRY, CONF_PROVEN);
    for (size_t i = 0; i < a->hint_count; ++i) {
        const hint *h = &a->hints[i];

        if (h->module == index && h->kind == HINT_ENTRY) {
            queue(&c, h->start, 0, WORK_ENTRY, CONF_PROVEN);
        }
    }
    drain(&c);
    if (a->speculate) {
        do {
            c.changed = false;
            scan_pointers(&c);
            drain(&c);
            ++rounds;
        } while (c.changed && rounds < MAX_ROUNDS);
    }
    if (rounds > a->rounds) {
        a->rounds = rounds;
    }
    for (unsigned level = 0; level < CONF_LEVELS; ++level) {
        free(c.lists[level].items);
    }
    *tables = c.tables;
}

/*
 * Runs passes until the set of tables whose size the layout confirms stops
 * growing: each pass treats the tables confirmed by the previous one as
 * bounded.
 */
static void analyze_module(analysis *a, size_t index)
{
    module *m = &a->modules[index];
    const size_t first_event = a->event_count;
    table_list confirmed = {NULL, 0, 0};
    unsigned passes = 0;

    for (;;) {
        table_list tables = {NULL, 0, 0};
        size_t added = 0;

        analyze_pass(a, index, &confirmed, &tables);
        ++passes;
        for (size_t i = 0; i < tables.count; ++i) {
            const table_record *t = &tables.items[i];

            if (t->guessed && table_list_size(&confirmed, t->base) == 0 &&
                table_end_confirmed(m, t)) {
                table_list_add(&confirmed, t->base, t->end, t->count, false);
                ++added;
            }
        }
        free(tables.items);
        if (added == 0 || passes == MAX_ROUNDS) {
            break;
        }
        reset_module(a, index, first_event);
    }
    free(confirmed.items);
    find_self_writes(a, index);
    count_labels(m);
    measure_gaps(a, index);
    V2_LOGI(LOG_TAG,
            "%-8s %5u instructions proven, %5u through guessed tables, %5u through code "
            "pointers; %u routines; %u pass%s",
            m->name, m->insns[CONF_PROVEN], m->insns[CONF_TABLE], m->insns[CONF_POINTER],
            m->functions, passes, passes == 1 ? "" : "es");
}

static int compare_events(const void *x, const void *y)
{
    const event *a = x;
    const event *b = y;

    if (a->module != b->module) {
        return a->module < b->module ? -1 : 1;
    }
    if (a->pc != b->pc) {
        return a->pc < b->pc ? -1 : 1;
    }
    return a->kind < b->kind ? -1 : (a->kind > b->kind ? 1 : 0);
}

static int compare_xrefs(const void *x, const void *y)
{
    const xref *a = x;
    const xref *b = y;

    if (a->to != b->to) {
        return a->to < b->to ? -1 : 1;
    }
    if (a->from != b->from) {
        return a->from < b->from ? -1 : 1;
    }
    return a->kind < b->kind ? -1 : (a->kind > b->kind ? 1 : 0);
}

void analyze_all(analysis *a)
{
    for (size_t i = 0; i < a->module_count; ++i) {
        if (a->modules[i].present) {
            analyze_module(a, i);
        }
    }
    qsort(a->events, a->event_count, sizeof a->events[0], compare_events);
    for (size_t i = 0; i < a->module_count; ++i) {
        module *m = &a->modules[i];
        size_t kept = 0;

        qsort(m->xrefs, m->xref_count, sizeof m->xrefs[0], compare_xrefs);
        /* Drop duplicates (the same reference found twice). */
        for (size_t j = 0; j < m->xref_count; ++j) {
            if (kept > 0 && m->xrefs[kept - 1].to == m->xrefs[j].to &&
                m->xrefs[kept - 1].from == m->xrefs[j].from &&
                m->xrefs[kept - 1].kind == m->xrefs[j].kind) {
                continue;
            }
            m->xrefs[kept++] = m->xrefs[j];
        }
        m->xref_count = kept;
    }
}
