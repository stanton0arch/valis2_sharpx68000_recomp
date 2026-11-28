/*
 * Motorola 68000 interpreter.
 *
 * Semantics follow the M68000 Programmer's Reference Manual (MC68000 column):
 * condition codes of every instruction, MOVEM register order and address
 * register updates, BCD arithmetic, shift and rotate counts, division
 * overflow, exception stack frames. Where the manual leaves flags undefined
 * (BCD V and N, division overflow N and Z), the values a real 68000 produces
 * as commonly documented are used.
 *
 * Timing: every word of the instruction and every word read or written costs
 * four clock periods; each instruction adds the internal periods that bring
 * its total to the execution times of the MC68000 User's Manual (section 8),
 * with the exact data-dependent times of multiplications (38 + 2n), divisions
 * (the algorithm the hardware follows) and bit operations on registers.
 */
#include "m68k/m68k_cpu.h"

#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

#include "m68k/m68k.h"

enum { CACHE_BITS = 16, CACHE_SIZE = 1u << CACHE_BITS };

typedef struct cache_entry {
    uint32_t pc; /* odd value: empty */
    uint8_t valid;
    uint8_t bytes[V2_M68K_MAX_LENGTH];
    v2_m68k_insn insn;
} cache_entry;

struct v2_m68k_internal {
    jmp_buf abort;
    bool abort_armed;
    bool group0;   /* building a bus or address error frame */
    bool nmi_seen; /* level 7 already taken while it stays requested */
    uint16_t opcode;
    uint64_t hits;
    uint64_t misses;
    cache_entry cache[CACHE_SIZE];
};

/* Effective address kinds once resolved. */
enum { K_NONE, K_D, K_A, K_MEM, K_IMM, K_SR, K_CCR, K_USP };

typedef struct ea {
    uint8_t kind;
    uint8_t reg;
    uint32_t addr; /* memory address, or the immediate value */
} ea;

static inline uint32_t size_mask(unsigned size)
{
    return size == 1 ? 0xFFu : (size == 2 ? 0xFFFFu : 0xFFFFFFFFu);
}

static inline uint32_t size_msb(unsigned size)
{
    return size == 1 ? 0x80u : (size == 2 ? 0x8000u : 0x80000000u);
}

static inline uint32_t sext8(uint32_t v)
{
    return (uint32_t)(int32_t)(int8_t)(uint8_t)v;
}

static inline uint32_t sext16(uint32_t v)
{
    return (uint32_t)(int32_t)(int16_t)(uint16_t)v;
}

/* ---------------------------------------------------------------------------------------------
 * Status register and stacks
 */

void v2_m68k_set_sr(v2_m68k_cpu *cpu, uint16_t sr)
{
    const bool was_super = (cpu->sr & V2_SR_S) != 0;
    const bool now_super = (sr & V2_SR_S) != 0;

    sr &= V2_SR_MASK;
    if (was_super != now_super) {
        if (was_super) {
            cpu->ssp = cpu->a[7];
            cpu->a[7] = cpu->usp;
        } else {
            cpu->usp = cpu->a[7];
            cpu->a[7] = cpu->ssp;
        }
    }
    cpu->sr = sr;
}

uint32_t v2_m68k_get_usp(const v2_m68k_cpu *cpu)
{
    return (cpu->sr & V2_SR_S) ? cpu->usp : cpu->a[7];
}

uint32_t v2_m68k_get_ssp(const v2_m68k_cpu *cpu)
{
    return (cpu->sr & V2_SR_S) ? cpu->a[7] : cpu->ssp;
}

void v2_m68k_set_usp(v2_m68k_cpu *cpu, uint32_t value)
{
    if (cpu->sr & V2_SR_S) {
        cpu->usp = value;
    } else {
        cpu->a[7] = value;
    }
}

void v2_m68k_set_ssp(v2_m68k_cpu *cpu, uint32_t value)
{
    if (cpu->sr & V2_SR_S) {
        cpu->a[7] = value;
    } else {
        cpu->ssp = value;
    }
}

/* ---------------------------------------------------------------------------------------------
 * Bus access
 */

static void halt(v2_m68k_cpu *cpu)
{
    cpu->halted = true;
    if (cpu->internal->abort_armed) {
        longjmp(cpu->internal->abort, 1);
    }
}

/* Group 0 exception: bus or address error. Does not return while the CPU runs. */
static void access_fault(v2_m68k_cpu *cpu, unsigned vector, uint32_t address, bool write,
                         bool fetch)
{
    struct v2_m68k_internal *in = cpu->internal;
    uint16_t old;
    uint16_t status;
    uint32_t handler;

    if (!in->abort_armed) {
        return; /* outside v2_m68k_run(): the access is made at the even address */
    }
    if (in->group0) {
        halt(cpu); /* double fault */
    }
    in->group0 = true;
    old = cpu->sr;
    v2_m68k_set_sr(cpu, (uint16_t)((old | V2_SR_S) & ~V2_SR_T));
    cpu->stopped = false;
    status = (uint16_t)((write ? 0 : 0x10) | (fetch ? 0x08 : 0) |
                        ((old & V2_SR_S) ? (fetch ? 6 : 5) : (fetch ? 2 : 1)));
    v2_m68k_push32(cpu, cpu->last_pc + 2);
    v2_m68k_push16(cpu, old);
    v2_m68k_push16(cpu, in->opcode);
    v2_m68k_push32(cpu, address);
    v2_m68k_push16(cpu, status);
    handler = v2_m68k_read32(cpu, vector * 4u);
    in->group0 = false;
    cpu->cycles += 14; /* 50 in all: 7 writes, 2 reads, 2 prefetches */
    if (handler & 1u) {
        halt(cpu);
    }
    cpu->pc = handler;
    if (cpu->on_exception != NULL) {
        cpu->on_exception(cpu->exception_context, cpu, vector, address);
    }
    longjmp(in->abort, 1);
}

uint8_t v2_m68k_read8(v2_m68k_cpu *cpu, uint32_t address)
{
    cpu->cycles += 4;
    return cpu->bus.read8(cpu->bus.context, address & V2_M68K_ADDRESS_MASK);
}

uint16_t v2_m68k_read16(v2_m68k_cpu *cpu, uint32_t address)
{
    if (address & 1u) {
        access_fault(cpu, V2_VEC_ADDRESS_ERROR, address, false, false);
        address &= ~1u;
    }
    cpu->cycles += 4;
    return cpu->bus.read16(cpu->bus.context, address & V2_M68K_ADDRESS_MASK);
}

uint32_t v2_m68k_read32(v2_m68k_cpu *cpu, uint32_t address)
{
    uint32_t high;

    if (address & 1u) {
        access_fault(cpu, V2_VEC_ADDRESS_ERROR, address, false, false);
        address &= ~1u;
    }
    cpu->cycles += 8;
    high = cpu->bus.read16(cpu->bus.context, address & V2_M68K_ADDRESS_MASK);
    return high << 16 | cpu->bus.read16(cpu->bus.context, (address + 2) & V2_M68K_ADDRESS_MASK);
}

void v2_m68k_write8(v2_m68k_cpu *cpu, uint32_t address, uint8_t value)
{
    cpu->cycles += 4;
    cpu->bus.write8(cpu->bus.context, address & V2_M68K_ADDRESS_MASK, value);
}

void v2_m68k_write16(v2_m68k_cpu *cpu, uint32_t address, uint16_t value)
{
    if (address & 1u) {
        access_fault(cpu, V2_VEC_ADDRESS_ERROR, address, true, false);
        address &= ~1u;
    }
    cpu->cycles += 4;
    cpu->bus.write16(cpu->bus.context, address & V2_M68K_ADDRESS_MASK, value);
}

void v2_m68k_write32(v2_m68k_cpu *cpu, uint32_t address, uint32_t value)
{
    if (address & 1u) {
        access_fault(cpu, V2_VEC_ADDRESS_ERROR, address, true, false);
        address &= ~1u;
    }
    cpu->cycles += 8;
    cpu->bus.write16(cpu->bus.context, address & V2_M68K_ADDRESS_MASK, (uint16_t)(value >> 16));
    cpu->bus.write16(cpu->bus.context, (address + 2) & V2_M68K_ADDRESS_MASK, (uint16_t)value);
}

void v2_m68k_push16(v2_m68k_cpu *cpu, uint16_t value)
{
    cpu->a[7] -= 2;
    v2_m68k_write16(cpu, cpu->a[7], value);
}

void v2_m68k_push32(v2_m68k_cpu *cpu, uint32_t value)
{
    cpu->a[7] -= 4;
    v2_m68k_write32(cpu, cpu->a[7], value);
}

uint16_t v2_m68k_pop16(v2_m68k_cpu *cpu)
{
    const uint16_t value = v2_m68k_read16(cpu, cpu->a[7]);

    cpu->a[7] += 2;
    return value;
}

uint32_t v2_m68k_pop32(v2_m68k_cpu *cpu)
{
    const uint32_t value = v2_m68k_read32(cpu, cpu->a[7]);

    cpu->a[7] += 4;
    return value;
}

static uint32_t read_sized(v2_m68k_cpu *cpu, uint32_t address, unsigned size)
{
    switch (size) {
    case 1:
        return v2_m68k_read8(cpu, address);
    case 2:
        return v2_m68k_read16(cpu, address);
    default:
        return v2_m68k_read32(cpu, address);
    }
}

static void write_sized(v2_m68k_cpu *cpu, uint32_t address, unsigned size, uint32_t value)
{
    switch (size) {
    case 1:
        v2_m68k_write8(cpu, address, (uint8_t)value);
        break;
    case 2:
        v2_m68k_write16(cpu, address, (uint16_t)value);
        break;
    default:
        v2_m68k_write32(cpu, address, value);
        break;
    }
}

/* ---------------------------------------------------------------------------------------------
 * Exceptions
 */

/*
 * Exception processing; internal is the time beyond the frame writes and the
 * vector read, so that TRAP, illegal opcodes and the like take 34 periods in
 * all, the opcode fetch included (CHK 40 + EA, division by zero 38 + EA).
 */
static void exception_timed(v2_m68k_cpu *cpu, unsigned vector, uint32_t stacked_pc,
                            unsigned internal)
{
    const uint16_t old = cpu->sr;
    uint32_t handler;

    v2_m68k_set_sr(cpu, (uint16_t)((old | V2_SR_S) & ~V2_SR_T));
    cpu->stopped = false;
    v2_m68k_push32(cpu, stacked_pc);
    v2_m68k_push16(cpu, old);
    handler = v2_m68k_read32(cpu, vector * 4u);
    cpu->cycles += internal;
    if (handler & 1u) {
        access_fault(cpu, V2_VEC_ADDRESS_ERROR, handler, false, true);
    }
    cpu->pc = handler;
    if (cpu->on_exception != NULL) {
        cpu->on_exception(cpu->exception_context, cpu, vector, stacked_pc);
    }
}

enum { EXCEPTION_INTERNAL = 10 };

void v2_m68k_exception(v2_m68k_cpu *cpu, unsigned vector, uint32_t stacked_pc)
{
    exception_timed(cpu, vector, stacked_pc, EXCEPTION_INTERNAL);
}

void v2_m68k_return_from_exception(v2_m68k_cpu *cpu)
{
    const uint16_t sr = v2_m68k_pop16(cpu);
    const uint32_t pc = v2_m68k_pop32(cpu);

    v2_m68k_set_sr(cpu, sr);
    cpu->pc = pc;
}

static void take_interrupt(v2_m68k_cpu *cpu, unsigned level)
{
    const uint16_t old = cpu->sr;
    int vector = cpu->bus.acknowledge != NULL ? cpu->bus.acknowledge(cpu->bus.context, level)
                                              : V2_M68K_AUTOVECTOR;
    uint32_t handler;

    if (vector == V2_M68K_AUTOVECTOR) {
        vector = (int)(V2_VEC_AUTOVECTOR + level);
    } else if (vector < 0 || vector > 255) {
        vector = V2_VEC_SPURIOUS;
    }
    v2_m68k_set_sr(cpu,
                   (uint16_t)(((old | V2_SR_S) & ~(V2_SR_T | V2_SR_IPL)) | (uint16_t)(level << 8)));
    cpu->stopped = false;
    v2_m68k_push32(cpu, cpu->pc);
    v2_m68k_push16(cpu, old);
    handler = v2_m68k_read32(cpu, (uint32_t)vector * 4u);
    cpu->cycles += 24; /* 44 in all, the acknowledge cycle included */
    if (handler & 1u) {
        access_fault(cpu, V2_VEC_ADDRESS_ERROR, handler, false, true);
    }
    cpu->pc = handler;
    if (cpu->on_exception != NULL) {
        cpu->on_exception(cpu->exception_context, cpu, (unsigned)vector, cpu->pc);
    }
}

/* True when an interrupt was taken. */
static bool check_interrupts(v2_m68k_cpu *cpu)
{
    const unsigned level = cpu->irq_level & 7u;
    const unsigned mask = (cpu->sr >> 8) & 7u;

    if (level < 7) {
        cpu->internal->nmi_seen = false;
        if (level <= mask) {
            return false;
        }
    } else {
        if (cpu->internal->nmi_seen) {
            return false;
        }
        cpu->internal->nmi_seen = true;
    }
    take_interrupt(cpu, level);
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * Effective addresses
 */

static uint32_t index_value(const v2_m68k_cpu *cpu, const v2_m68k_operand *o)
{
    const uint32_t v = o->index < 8 ? cpu->d[o->index] : cpu->a[o->index - 8];

    return o->index_long ? v : sext16(v);
}

/* Byte accesses through A7 move it by two to keep the stack word-aligned. */
static inline uint32_t step_of(unsigned reg, unsigned size)
{
    return (size == 1 && reg == 7) ? 2u : size;
}

static void resolve(v2_m68k_cpu *cpu, const v2_m68k_operand *o, unsigned size, ea *e)
{
    e->reg = o->reg;
    e->addr = 0;
    switch (o->mode) {
    case V2_AM_DN:
        e->kind = K_D;
        break;
    case V2_AM_AN:
        e->kind = K_A;
        break;
    case V2_AM_AN_IND:
        e->kind = K_MEM;
        e->addr = cpu->a[o->reg];
        break;
    case V2_AM_AN_POST:
        e->kind = K_MEM;
        e->addr = cpu->a[o->reg];
        cpu->a[o->reg] += step_of(o->reg, size);
        break;
    case V2_AM_AN_PRE:
        e->kind = K_MEM;
        cpu->a[o->reg] -= step_of(o->reg, size);
        e->addr = cpu->a[o->reg];
        cpu->cycles += 2;
        break;
    case V2_AM_AN_DISP:
        e->kind = K_MEM;
        e->addr = cpu->a[o->reg] + (uint32_t)o->disp;
        break;
    case V2_AM_AN_INDEX:
        e->kind = K_MEM;
        e->addr = cpu->a[o->reg] + (uint32_t)o->disp + index_value(cpu, o);
        cpu->cycles += 2;
        break;
    case V2_AM_ABS_W:
    case V2_AM_ABS_L:
    case V2_AM_PC_DISP:
        e->kind = K_MEM;
        e->addr = o->value;
        break;
    case V2_AM_PC_INDEX:
        e->kind = K_MEM;
        e->addr = o->value + index_value(cpu, o);
        cpu->cycles += 2;
        break;
    case V2_AM_IMM:
        e->kind = K_IMM;
        e->addr = o->value;
        break;
    case V2_AM_SR:
        e->kind = K_SR;
        break;
    case V2_AM_CCR:
        e->kind = K_CCR;
        break;
    case V2_AM_USP:
        e->kind = K_USP;
        break;
    default:
        e->kind = K_NONE;
        break;
    }
}

static uint32_t ea_read(v2_m68k_cpu *cpu, const ea *e, unsigned size)
{
    switch (e->kind) {
    case K_D:
        return cpu->d[e->reg] & size_mask(size);
    case K_A:
        return cpu->a[e->reg] & size_mask(size);
    case K_MEM:
        return read_sized(cpu, e->addr, size);
    case K_IMM:
        return e->addr & size_mask(size);
    case K_SR:
        return cpu->sr;
    case K_CCR:
        return cpu->sr & 0xFFu;
    case K_USP:
        return cpu->usp;
    default:
        return 0;
    }
}

static void ea_write(v2_m68k_cpu *cpu, const ea *e, unsigned size, uint32_t value)
{
    switch (e->kind) {
    case K_D: {
        const uint32_t mask = size_mask(size);

        cpu->d[e->reg] = (cpu->d[e->reg] & ~mask) | (value & mask);
        break;
    }
    case K_A:
        cpu->a[e->reg] = value;
        break;
    case K_MEM:
        write_sized(cpu, e->addr, size, value);
        break;
    case K_SR:
        v2_m68k_set_sr(cpu, (uint16_t)value);
        break;
    case K_CCR:
        cpu->sr = (uint16_t)((cpu->sr & 0xFF00u) | (value & 0x1Fu));
        break;
    case K_USP:
        cpu->usp = value;
        break;
    default:
        break;
    }
}

/* ---------------------------------------------------------------------------------------------
 * Condition codes and arithmetic
 */

static void flags_logic(v2_m68k_cpu *cpu, unsigned size, uint32_t r)
{
    uint16_t sr = (uint16_t)(cpu->sr & ~(V2_SR_N | V2_SR_Z | V2_SR_V | V2_SR_C));

    r &= size_mask(size);
    if (r == 0) {
        sr |= V2_SR_Z;
    }
    if (r & size_msb(size)) {
        sr |= V2_SR_N;
    }
    cpu->sr = sr;
}

/* d + s + x. extended: ADDX rules for Z (cleared when non-zero, unchanged otherwise). */
static uint32_t do_add(v2_m68k_cpu *cpu, unsigned size, uint32_t s, uint32_t d, uint32_t x,
                       bool extended)
{
    const uint32_t mask = size_mask(size);
    const uint32_t msb = size_msb(size);
    uint32_t r;
    uint16_t sr;

    s &= mask;
    d &= mask;
    r = (s + d + x) & mask;
    sr = (uint16_t)(cpu->sr & ~(V2_SR_X | V2_SR_N | V2_SR_V | V2_SR_C | (extended ? 0 : V2_SR_Z)));
    if (((s & d) | (~r & d) | (s & ~r)) & msb) {
        sr |= V2_SR_X | V2_SR_C;
    }
    if (((s ^ r) & (d ^ r)) & msb) {
        sr |= V2_SR_V;
    }
    if (r & msb) {
        sr |= V2_SR_N;
    }
    if (extended) {
        if (r != 0) {
            sr &= (uint16_t)~V2_SR_Z;
        }
    } else if (r == 0) {
        sr |= V2_SR_Z;
    }
    cpu->sr = sr;
    return r;
}

/* d - s - x. compare: CMP rules (X unchanged). */
static uint32_t do_sub(v2_m68k_cpu *cpu, unsigned size, uint32_t s, uint32_t d, uint32_t x,
                       bool extended, bool compare)
{
    const uint32_t mask = size_mask(size);
    const uint32_t msb = size_msb(size);
    uint32_t r;
    uint16_t sr;
    uint16_t cleared = V2_SR_N | V2_SR_V | V2_SR_C;

    s &= mask;
    d &= mask;
    r = (d - s - x) & mask;
    if (!compare) {
        cleared |= V2_SR_X;
    }
    if (!extended) {
        cleared |= V2_SR_Z;
    }
    sr = (uint16_t)(cpu->sr & ~cleared);
    if (((s & ~d) | (r & ~d) | (s & r)) & msb) {
        sr |= compare ? V2_SR_C : (V2_SR_X | V2_SR_C);
    }
    if (((s ^ d) & (r ^ d)) & msb) {
        sr |= V2_SR_V;
    }
    if (r & msb) {
        sr |= V2_SR_N;
    }
    if (extended) {
        if (r != 0) {
            sr &= (uint16_t)~V2_SR_Z;
        }
    } else if (r == 0) {
        sr |= V2_SR_Z;
    }
    cpu->sr = sr;
    return r;
}

static uint32_t x_bit(const v2_m68k_cpu *cpu)
{
    return (cpu->sr & V2_SR_X) ? 1u : 0u;
}

/* BCD addition dst + src + X; V and N follow the usual 68000 behaviour. */
static uint32_t do_abcd(v2_m68k_cpu *cpu, uint32_t src, uint32_t dst)
{
    uint32_t r = (src & 0x0Fu) + (dst & 0x0Fu) + x_bit(cpu);
    uint32_t v = ~r;
    uint16_t sr = (uint16_t)(cpu->sr & ~(V2_SR_X | V2_SR_C | V2_SR_V | V2_SR_N));

    if (r > 9) {
        r += 6;
    }
    r += (src & 0xF0u) + (dst & 0xF0u);
    if (r > 0x99) {
        r -= 0xA0;
        sr |= V2_SR_X | V2_SR_C;
    }
    v &= r;
    if (v & 0x80u) {
        sr |= V2_SR_V;
    }
    r &= 0xFFu;
    if (r & 0x80u) {
        sr |= V2_SR_N;
    }
    if (r != 0) {
        sr &= (uint16_t)~V2_SR_Z;
    }
    cpu->sr = sr;
    return r;
}

/* BCD subtraction dst - src - X. */
static uint32_t do_sbcd(v2_m68k_cpu *cpu, uint32_t src, uint32_t dst)
{
    uint32_t r = (dst & 0x0Fu) - (src & 0x0Fu) - x_bit(cpu);
    uint32_t v = ~r;
    uint16_t sr = (uint16_t)(cpu->sr & ~(V2_SR_X | V2_SR_C | V2_SR_V | V2_SR_N));

    if (r > 9) {
        r -= 6;
    }
    r += (dst & 0xF0u) - (src & 0xF0u);
    if (r > 0x99) {
        r += 0xA0;
        sr |= V2_SR_X | V2_SR_C;
    }
    r &= 0xFFu;
    v &= r;
    if (v & 0x80u) {
        sr |= V2_SR_V;
    }
    if (r & 0x80u) {
        sr |= V2_SR_N;
    }
    if (r != 0) {
        sr &= (uint16_t)~V2_SR_Z;
    }
    cpu->sr = sr;
    return r;
}

/* BCD negation 0 - dst - X. */
static uint32_t do_nbcd(v2_m68k_cpu *cpu, uint32_t dst)
{
    uint32_t r = (0x9Au - (dst & 0xFFu) - x_bit(cpu)) & 0xFFu;
    uint16_t sr = (uint16_t)(cpu->sr & ~(V2_SR_X | V2_SR_C | V2_SR_V | V2_SR_N));

    if (r != 0x9A) {
        uint32_t v = ~r;

        if ((r & 0x0Fu) == 0x0A) {
            r = (r & 0xF0u) + 0x10u;
        }
        r &= 0xFFu;
        v &= r;
        if (v & 0x80u) {
            sr |= V2_SR_V;
        }
        if (r != 0) {
            sr &= (uint16_t)~V2_SR_Z;
        }
        sr |= V2_SR_X | V2_SR_C;
    } else {
        r = 0;
    }
    if (r & 0x80u) {
        sr |= V2_SR_N;
    }
    cpu->sr = sr;
    return r;
}

/* Shifts and rotates by count (0-63). */
static uint32_t do_shift(v2_m68k_cpu *cpu, unsigned mnemonic, unsigned size, uint32_t value,
                         unsigned count)
{
    const uint32_t mask = size_mask(size);
    const uint32_t msb = size_msb(size);
    uint32_t v = value & mask;
    uint32_t x = x_bit(cpu);
    bool carry = false;
    bool overflow = false;
    uint16_t sr = (uint16_t)(cpu->sr & ~(V2_SR_N | V2_SR_Z | V2_SR_V | V2_SR_C));

    if (count == 0) {
        if (mnemonic == V2_OP_ROXL || mnemonic == V2_OP_ROXR) {
            carry = x != 0;
        }
    } else {
        for (unsigned i = 0; i < count; ++i) {
            switch (mnemonic) {
            case V2_OP_ASL: {
                const uint32_t shifted = (v << 1) & mask;

                carry = (v & msb) != 0;
                if ((shifted ^ v) & msb) {
                    overflow = true;
                }
                v = shifted;
                break;
            }
            case V2_OP_LSL:
                carry = (v & msb) != 0;
                v = (v << 1) & mask;
                break;
            case V2_OP_ASR:
                carry = (v & 1u) != 0;
                v = (v >> 1) | (v & msb);
                break;
            case V2_OP_LSR:
                carry = (v & 1u) != 0;
                v >>= 1;
                break;
            case V2_OP_ROL:
                carry = (v & msb) != 0;
                v = ((v << 1) | (carry ? 1u : 0u)) & mask;
                break;
            case V2_OP_ROR:
                carry = (v & 1u) != 0;
                v = (v >> 1) | (carry ? msb : 0u);
                break;
            case V2_OP_ROXL:
                carry = (v & msb) != 0;
                v = ((v << 1) | x) & mask;
                x = carry ? 1u : 0u;
                break;
            default: /* ROXR */
                carry = (v & 1u) != 0;
                v = (v >> 1) | (x ? msb : 0u);
                x = carry ? 1u : 0u;
                break;
            }
        }
        if (mnemonic != V2_OP_ROL && mnemonic != V2_OP_ROR) {
            sr = (uint16_t)((sr & ~V2_SR_X) | (carry ? V2_SR_X : 0));
        }
    }
    if (carry) {
        sr |= V2_SR_C;
    }
    if (overflow) {
        sr |= V2_SR_V;
    }
    if (v == 0) {
        sr |= V2_SR_Z;
    }
    if (v & msb) {
        sr |= V2_SR_N;
    }
    cpu->sr = sr;
    return v;
}

static bool condition(uint16_t sr, unsigned cond)
{
    const bool c = (sr & V2_SR_C) != 0;
    const bool v = (sr & V2_SR_V) != 0;
    const bool z = (sr & V2_SR_Z) != 0;
    const bool n = (sr & V2_SR_N) != 0;

    switch (cond & 15u) {
    case 0:
        return true;
    case 1:
        return false;
    case 2:
        return !c && !z;
    case 3:
        return c || z;
    case 4:
        return !c;
    case 5:
        return c;
    case 6:
        return !z;
    case 7:
        return z;
    case 8:
        return !v;
    case 9:
        return v;
    case 10:
        return !n;
    case 11:
        return n;
    case 12:
        return n == v;
    case 13:
        return n != v;
    case 14:
        return !z && n == v;
    default:
        return z || n != v;
    }
}

/* ---------------------------------------------------------------------------------------------
 * Instruction groups
 */

/* Binary operation src, dst -> dst (ADD, SUB, AND, OR, EOR and their immediate forms). */
static void binary(v2_m68k_cpu *cpu, const v2_m68k_insn *in, unsigned op)
{
    const unsigned size = in->size;
    ea s;
    ea d;
    uint32_t sv;
    uint32_t dv;
    uint32_t r;

    resolve(cpu, &in->op[0], size, &s);
    sv = ea_read(cpu, &s, size);
    resolve(cpu, &in->op[1], size, &d);
    if (d.kind == K_A) {
        /* ADDQ and SUBQ to an address register: whole register, no flags. */
        cpu->a[d.reg] = (op == V2_OP_ADD) ? cpu->a[d.reg] + sv : cpu->a[d.reg] - sv;
        cpu->cycles += 4;
        return;
    }
    if (d.kind == K_CCR || d.kind == K_SR) {
        dv = d.kind == K_CCR ? (cpu->sr & 0xFFu) : cpu->sr;
        r = op == V2_OP_AND ? (dv & sv) : (op == V2_OP_OR ? (dv | sv) : (dv ^ sv));
        ea_write(cpu, &d, size, r);
        cpu->cycles += 12;
        return;
    }
    dv = ea_read(cpu, &d, size);
    switch (op) {
    case V2_OP_ADD:
        r = do_add(cpu, size, sv, dv, 0, false);
        break;
    case V2_OP_SUB:
        r = do_sub(cpu, size, sv, dv, 0, false, false);
        break;
    case V2_OP_AND:
        r = dv & sv;
        flags_logic(cpu, size, r);
        break;
    case V2_OP_OR:
        r = dv | sv;
        flags_logic(cpu, size, r);
        break;
    default:
        r = dv ^ sv;
        flags_logic(cpu, size, r);
        break;
    }
    ea_write(cpu, &d, size, r);
    if (size == 4 && d.kind == K_D) {
        /* Long operation into a data register: 6 + EA, 8 + EA from a register or immediate. */
        cpu->cycles += (s.kind == K_D || s.kind == K_A || s.kind == K_IMM) ? 4u : 2u;
    }
}

static void compare(v2_m68k_cpu *cpu, const v2_m68k_insn *in)
{
    const unsigned size = in->size;
    ea s;
    ea d;
    uint32_t sv;
    uint32_t dv;

    resolve(cpu, &in->op[0], size, &s);
    sv = ea_read(cpu, &s, size);
    resolve(cpu, &in->op[1], size, &d);
    if (in->mnemonic == V2_OP_CMPA) {
        if (size == 2) {
            sv = sext16(sv);
        }
        do_sub(cpu, 4, sv, cpu->a[d.reg], 0, false, true);
        cpu->cycles += 2;
        return;
    }
    dv = ea_read(cpu, &d, size);
    do_sub(cpu, size, sv, dv, 0, false, true);
    if (size == 4 && d.kind == K_D) {
        cpu->cycles += 2; /* CMP.L <ea>,Dn: 6 + EA; CMPI.L #,Dn: 14 */
    }
}

static void unary(v2_m68k_cpu *cpu, const v2_m68k_insn *in)
{
    const unsigned size = in->size;
    ea d;
    uint32_t v;
    uint32_t r;

    resolve(cpu, &in->op[0], size, &d);
    switch (in->mnemonic) {
    case V2_OP_CLR:
        ea_write(cpu, &d, size, 0);
        cpu->sr = (uint16_t)((cpu->sr & ~(V2_SR_N | V2_SR_V | V2_SR_C)) | V2_SR_Z);
        if (d.kind == K_D) {
            cpu->cycles += size == 4 ? 2u : 0u;
        } else {
            cpu->cycles += size == 4 ? 8u : 4u; /* the 68000 reads the operand first */
        }
        return;
    case V2_OP_TST:
        flags_logic(cpu, size, ea_read(cpu, &d, size));
        return;
    default:
        break;
    }
    v = ea_read(cpu, &d, size);
    switch (in->mnemonic) {
    case V2_OP_NOT:
        r = ~v;
        flags_logic(cpu, size, r);
        break;
    case V2_OP_NEG:
        r = do_sub(cpu, size, v, 0, 0, false, false);
        break;
    case V2_OP_NEGX:
        r = do_sub(cpu, size, v, 0, x_bit(cpu), true, false);
        break;
    case V2_OP_NBCD:
        r = do_nbcd(cpu, v);
        break;
    default: /* TAS */
        flags_logic(cpu, 1, v);
        r = v | 0x80u;
        break;
    }
    ea_write(cpu, &d, size, r);
    if (d.kind == K_D) {
        if (size == 4 || in->mnemonic == V2_OP_NBCD) {
            cpu->cycles += 2; /* NEG, NEGX, NOT .L Dn: 6; NBCD Dn: 6 */
        }
    } else if (in->mnemonic == V2_OP_TAS) {
        cpu->cycles += 2; /* read-modify-write cycle: 10 + EA */
    }
}

/* ADDX, SUBX, ABCD, SBCD. */
static void extended(v2_m68k_cpu *cpu, const v2_m68k_insn *in)
{
    const unsigned size = in->size;
    ea s;
    ea d;
    uint32_t sv;
    uint32_t dv;
    uint32_t r;

    resolve(cpu, &in->op[0], size, &s);
    sv = ea_read(cpu, &s, size);
    resolve(cpu, &in->op[1], size, &d);
    dv = ea_read(cpu, &d, size);
    switch (in->mnemonic) {
    case V2_OP_ADDX:
        r = do_add(cpu, size, sv, dv, x_bit(cpu), true);
        break;
    case V2_OP_SUBX:
        r = do_sub(cpu, size, sv, dv, x_bit(cpu), true, false);
        break;
    case V2_OP_ABCD:
        r = do_abcd(cpu, sv, dv);
        break;
    default:
        r = do_sbcd(cpu, sv, dv);
        break;
    }
    ea_write(cpu, &d, size, r);
    if (d.kind == K_D) {
        /* ADDX, SUBX: 4, .L 8; ABCD, SBCD: 6. */
        if (in->mnemonic == V2_OP_ABCD || in->mnemonic == V2_OP_SBCD) {
            cpu->cycles += 2;
        } else if (size == 4) {
            cpu->cycles += 4;
        }
    } else {
        cpu->cycles -= 2; /* -(Ay),-(Ax): 18, .L 30, the two decrements overlapping */
    }
}

/*
 * Execution times without the effective address, opcode fetch included.
 * MULU: 38 + 2n, n the number of ones in the source; MULS: 38 + 2n, n the
 * number of 01 or 10 pairs in the source with a zero appended below it.
 */
static unsigned mul_cycles(bool is_signed, uint16_t source)
{
    uint32_t bits = source;
    unsigned n = 0;

    if (is_signed) {
        const uint32_t x = (uint32_t)source << 1;

        bits = (x ^ (x >> 1)) & 0xFFFFu;
    }
    for (; bits != 0; bits &= bits - 1u) {
        ++n;
    }
    return 38u + 2u * n;
}

/*
 * Division times follow the steps of the 68000's division algorithm (as
 * measured on the chip by J. Cwik): an overflow is detected at once, then
 * each of the 15 quotient bits costs according to the partial remainders.
 */
static unsigned divu_cycles(uint32_t dividend, uint16_t divisor)
{
    const uint32_t hdivisor = (uint32_t)divisor << 16;
    unsigned mcycles = 38;

    if ((dividend >> 16) >= divisor) {
        return 10;
    }
    for (unsigned i = 0; i < 15; ++i) {
        const uint32_t before = dividend;

        dividend <<= 1;
        if (before & 0x80000000u) {
            dividend -= hdivisor;
        } else {
            mcycles += 2;
            if (dividend >= hdivisor) {
                dividend -= hdivisor;
                --mcycles;
            }
        }
    }
    return mcycles * 2u;
}

static unsigned divs_cycles(int32_t dividend, int16_t divisor)
{
    const uint32_t adividend = dividend < 0 ? 0u - (uint32_t)dividend : (uint32_t)dividend;
    const uint32_t adivisor = divisor < 0 ? (uint32_t)(0 - (int32_t)divisor) : (uint32_t)divisor;
    unsigned mcycles = 6;
    uint32_t quotient;

    if (dividend < 0) {
        ++mcycles;
    }
    if ((adividend >> 16) >= adivisor) {
        return (mcycles + 2u) * 2u;
    }
    quotient = adividend / adivisor;
    mcycles += 55;
    if (divisor >= 0) {
        if (dividend >= 0) {
            --mcycles;
        } else {
            ++mcycles;
        }
    }
    for (unsigned i = 0; i < 15; ++i) {
        if ((quotient & 0x8000u) == 0) {
            ++mcycles;
        }
        quotient <<= 1;
    }
    return mcycles * 2u;
}

static void muldiv(v2_m68k_cpu *cpu, const v2_m68k_insn *in)
{
    const unsigned reg = in->op[1].reg;
    ea s;
    uint32_t sv;
    uint16_t sr = (uint16_t)(cpu->sr & ~(V2_SR_N | V2_SR_Z | V2_SR_V | V2_SR_C));

    resolve(cpu, &in->op[0], 2, &s);
    sv = ea_read(cpu, &s, 2);
    switch (in->mnemonic) {
    case V2_OP_MULU: {
        const uint32_t r = (cpu->d[reg] & 0xFFFFu) * sv;

        cpu->d[reg] = r;
        cpu->sr = sr;
        flags_logic(cpu, 4, r);
        cpu->cycles += mul_cycles(false, (uint16_t)sv) - 4u;
        return;
    }
    case V2_OP_MULS: {
        const uint32_t r =
            (uint32_t)((int32_t)(int16_t)(uint16_t)cpu->d[reg] * (int32_t)(int16_t)(uint16_t)sv);

        cpu->d[reg] = r;
        flags_logic(cpu, 4, r);
        cpu->cycles += mul_cycles(true, (uint16_t)sv) - 4u;
        return;
    }
    case V2_OP_DIVU: {
        const uint32_t dividend = cpu->d[reg];
        uint32_t quotient;

        if (sv == 0) {
            cpu->sr = sr;
            exception_timed(cpu, V2_VEC_ZERO_DIVIDE, cpu->pc, 14);
            return;
        }
        quotient = dividend / sv;
        cpu->cycles += divu_cycles(dividend, (uint16_t)sv) - 4u;
        if (quotient > 0xFFFFu) {
            cpu->sr = (uint16_t)(sr | V2_SR_V | V2_SR_N);
            return;
        }
        cpu->d[reg] = (dividend % sv) << 16 | quotient;
        if (quotient == 0) {
            sr |= V2_SR_Z;
        }
        if (quotient & 0x8000u) {
            sr |= V2_SR_N;
        }
        cpu->sr = sr;
        return;
    }
    default: { /* DIVS */
        const int32_t dividend = (int32_t)cpu->d[reg];
        const int32_t divisor = (int16_t)(uint16_t)sv;
        int32_t quotient;
        int32_t remainder;

        if (divisor == 0) {
            cpu->sr = sr;
            exception_timed(cpu, V2_VEC_ZERO_DIVIDE, cpu->pc, 14);
            return;
        }
        cpu->cycles += divs_cycles(dividend, (int16_t)divisor) - 4u;
        if (dividend == INT32_MIN && divisor == -1) {
            cpu->sr = (uint16_t)(sr | V2_SR_V | V2_SR_N);
            return;
        }
        quotient = dividend / divisor;
        remainder = dividend % divisor;
        if (quotient < -32768 || quotient > 32767) {
            cpu->sr = (uint16_t)(sr | V2_SR_V | V2_SR_N);
            return;
        }
        cpu->d[reg] = ((uint32_t)remainder & 0xFFFFu) << 16 | ((uint32_t)quotient & 0xFFFFu);
        if (quotient == 0) {
            sr |= V2_SR_Z;
        }
        if (quotient < 0) {
            sr |= V2_SR_N;
        }
        cpu->sr = sr;
        return;
    }
    }
}

static void shift(v2_m68k_cpu *cpu, const v2_m68k_insn *in)
{
    if (in->operand_count == 1) {
        ea d;
        uint32_t v;

        resolve(cpu, &in->op[0], 2, &d);
        v = ea_read(cpu, &d, 2);
        ea_write(cpu, &d, 2, do_shift(cpu, in->mnemonic, 2, v, 1));
        return;
    }
    {
        const unsigned size = in->size;
        const unsigned reg = in->op[1].reg;
        const unsigned count =
            in->op[0].mode == V2_AM_IMM ? in->op[0].value : (cpu->d[in->op[0].reg] & 63u);
        const uint32_t mask = size_mask(size);
        const uint32_t r = do_shift(cpu, in->mnemonic, size, cpu->d[reg], count);

        cpu->d[reg] = (cpu->d[reg] & ~mask) | (r & mask);
        cpu->cycles += 2u + 2u * count + (size == 4 ? 2u : 0u); /* 6 + 2n, .L 8 + 2n */
    }
}

static void bit_operation(v2_m68k_cpu *cpu, const v2_m68k_insn *in)
{
    uint32_t bit = in->op[0].mode == V2_AM_IMM ? in->op[0].value : cpu->d[in->op[0].reg];
    ea d;
    uint32_t v;
    uint32_t mask;

    resolve(cpu, &in->op[1], in->size, &d);
    if (d.kind == K_D) {
        bit &= 31u;
        v = cpu->d[d.reg];
    } else {
        bit &= 7u;
        v = ea_read(cpu, &d, 1);
    }
    mask = 1u << bit;
    if (v & mask) {
        cpu->sr &= (uint16_t)~V2_SR_Z;
    } else {
        cpu->sr |= V2_SR_Z;
    }
    switch (in->mnemonic) {
    case V2_OP_BTST:
        if (d.kind == K_D) {
            cpu->cycles += 2; /* Dn,Dn: 6; #,Dn: 10 */
        }
        return;
    case V2_OP_BCHG:
        v ^= mask;
        break;
    case V2_OP_BCLR:
        v &= ~mask;
        break;
    default:
        v |= mask;
        break;
    }
    if (d.kind == K_D) {
        /* BCHG, BSET: 6 (bits 0-15) or 8, BCLR: 8 or 10; 4 more with a static bit number. */
        cpu->d[d.reg] = v;
        cpu->cycles += (in->mnemonic == V2_OP_BCLR ? 4u : 2u) + (bit >= 16 ? 2u : 0u);
    } else {
        ea_write(cpu, &d, 1, v);
    }
}

static void movem(v2_m68k_cpu *cpu, const v2_m68k_insn *in)
{
    const unsigned size = in->size;

    if (in->op[0].mode == V2_AM_REGLIST) {
        const uint32_t list = in->op[0].value;
        const v2_m68k_operand *m = &in->op[1];

        if (m->mode == V2_AM_AN_PRE) {
            uint32_t address = cpu->a[m->reg];

            for (int i = 15; i >= 0; --i) {
                if (list & (1u << i)) {
                    const uint32_t v = i < 8 ? cpu->d[i] : cpu->a[i - 8];

                    address -= size;
                    write_sized(cpu, address, size, v);
                }
            }
            cpu->a[m->reg] = address;
        } else {
            ea e;
            uint32_t address;

            resolve(cpu, m, size, &e);
            address = e.addr;
            for (unsigned i = 0; i < 16; ++i) {
                if (list & (1u << i)) {
                    write_sized(cpu, address, size, i < 8 ? cpu->d[i] : cpu->a[i - 8]);
                    address += size;
                }
            }
        }
        return;
    }
    {
        const uint32_t list = in->op[1].value;
        const v2_m68k_operand *m = &in->op[0];
        uint32_t address;

        cpu->cycles += 4; /* memory to registers: one more read than registers (12 + 4n) */
        if (m->mode == V2_AM_AN_POST) {
            address = cpu->a[m->reg];
        } else {
            ea e;

            resolve(cpu, m, size, &e);
            address = e.addr;
        }
        for (unsigned i = 0; i < 16; ++i) {
            if (list & (1u << i)) {
                uint32_t v = read_sized(cpu, address, size);

                if (size == 2) {
                    v = sext16(v);
                }
                if (i < 8) {
                    cpu->d[i] = v;
                } else {
                    cpu->a[i - 8] = v;
                }
                address += size;
            }
        }
        if (m->mode == V2_AM_AN_POST) {
            cpu->a[m->reg] = address;
        }
    }
}

static void movep(v2_m68k_cpu *cpu, const v2_m68k_insn *in)
{
    if (in->op[0].mode == V2_AM_DN) {
        const uint32_t v = cpu->d[in->op[0].reg];
        const uint32_t address = cpu->a[in->op[1].reg] + (uint32_t)in->op[1].disp;

        if (in->size == 4) {
            v2_m68k_write8(cpu, address, (uint8_t)(v >> 24));
            v2_m68k_write8(cpu, address + 2, (uint8_t)(v >> 16));
            v2_m68k_write8(cpu, address + 4, (uint8_t)(v >> 8));
            v2_m68k_write8(cpu, address + 6, (uint8_t)v);
        } else {
            v2_m68k_write8(cpu, address, (uint8_t)(v >> 8));
            v2_m68k_write8(cpu, address + 2, (uint8_t)v);
        }
    } else {
        const uint32_t address = cpu->a[in->op[0].reg] + (uint32_t)in->op[0].disp;
        const unsigned reg = in->op[1].reg;

        if (in->size == 4) {
            uint32_t v = (uint32_t)v2_m68k_read8(cpu, address) << 24;

            v |= (uint32_t)v2_m68k_read8(cpu, address + 2) << 16;
            v |= (uint32_t)v2_m68k_read8(cpu, address + 4) << 8;
            v |= v2_m68k_read8(cpu, address + 6);
            cpu->d[reg] = v;
        } else {
            uint32_t v = (uint32_t)v2_m68k_read8(cpu, address) << 8;

            v |= v2_m68k_read8(cpu, address + 2);
            cpu->d[reg] = (cpu->d[reg] & 0xFFFF0000u) | v;
        }
    }
}

static void move(v2_m68k_cpu *cpu, const v2_m68k_insn *in)
{
    const unsigned size = in->size;
    ea s;
    ea d;
    uint32_t v;

    resolve(cpu, &in->op[0], size, &s);
    v = ea_read(cpu, &s, size);
    resolve(cpu, &in->op[1], size, &d);
    if (in->op[1].mode == V2_AM_AN_PRE) {
        cpu->cycles -= 2; /* a predecremented destination costs no more than (An) */
    }
    ea_write(cpu, &d, size, v);
    if (s.kind == K_SR || s.kind == K_USP || d.kind == K_SR || d.kind == K_CCR || d.kind == K_USP) {
        if (d.kind == K_SR || d.kind == K_CCR) {
            cpu->cycles += 8; /* 12 + EA */
        } else if (s.kind == K_SR) {
            cpu->cycles += d.kind == K_D ? 2u : 4u; /* Dn: 6; memory: 8 + EA, read first */
        }
        return; /* MOVE to or from SR, to CCR, and MOVE USP leave the flags alone */
    }
    flags_logic(cpu, size, v);
}

/* ---------------------------------------------------------------------------------------------
 * Dispatch
 */

static bool indexed(const v2_m68k_operand *o)
{
    return o->mode == V2_AM_AN_INDEX || o->mode == V2_AM_PC_INDEX;
}

/*
 * Internal time of JMP and JSR by addressing mode, beyond the words fetched:
 * JMP takes 8 with (An), 10 with d16(An), (xxx).W or d16(PC), 12 with (xxx).L
 * and 14 indexed; JSR 8 more for the return address.
 */
static unsigned jump_extra(const v2_m68k_operand *o)
{
    switch (o->mode) {
    case V2_AM_AN_IND:
    case V2_AM_AN_INDEX:
    case V2_AM_PC_INDEX:
        return 4;
    case V2_AM_ABS_L:
        return 0;
    default:
        return 2;
    }
}

static void execute(v2_m68k_cpu *cpu, const v2_m68k_insn *in)
{
    const uint32_t next = in->pc + in->length;
    const unsigned size = in->size;
    ea e;

    cpu->pc = next;
    cpu->cycles += (uint64_t)in->length * 2u;

    switch (in->mnemonic) {
    case V2_OP_MOVE:
        move(cpu, in);
        break;
    case V2_OP_MOVEA: {
        uint32_t v;

        resolve(cpu, &in->op[0], size, &e);
        v = ea_read(cpu, &e, size);
        cpu->a[in->op[1].reg] = size == 2 ? sext16(v) : v;
        break;
    }
    case V2_OP_MOVEQ:
        cpu->d[in->op[1].reg] = in->op[0].value;
        flags_logic(cpu, 4, in->op[0].value);
        break;
    case V2_OP_MOVEM:
        movem(cpu, in);
        break;
    case V2_OP_MOVEP:
        movep(cpu, in);
        break;

    case V2_OP_ADD:
    case V2_OP_ADDI:
    case V2_OP_ADDQ:
        binary(cpu, in, V2_OP_ADD);
        break;
    case V2_OP_SUB:
    case V2_OP_SUBI:
    case V2_OP_SUBQ:
        binary(cpu, in, V2_OP_SUB);
        break;
    case V2_OP_AND:
    case V2_OP_ANDI:
        binary(cpu, in, V2_OP_AND);
        break;
    case V2_OP_OR:
    case V2_OP_ORI:
        binary(cpu, in, V2_OP_OR);
        break;
    case V2_OP_EOR:
    case V2_OP_EORI:
        binary(cpu, in, V2_OP_EOR);
        break;
    case V2_OP_ADDA:
    case V2_OP_SUBA: {
        uint32_t v;

        resolve(cpu, &in->op[0], size, &e);
        v = ea_read(cpu, &e, size);
        if (size == 2) {
            v = sext16(v);
        }
        if (in->mnemonic == V2_OP_ADDA) {
            cpu->a[in->op[1].reg] += v;
        } else {
            cpu->a[in->op[1].reg] -= v;
        }
        /* .W: 8 + EA; .L: 6 + EA, 8 + EA from a register or immediate. */
        cpu->cycles += (size == 2 || e.kind == K_D || e.kind == K_A || e.kind == K_IMM) ? 4u : 2u;
        break;
    }
    case V2_OP_ADDX:
    case V2_OP_SUBX:
    case V2_OP_ABCD:
    case V2_OP_SBCD:
        extended(cpu, in);
        break;
    case V2_OP_CMP:
    case V2_OP_CMPA:
    case V2_OP_CMPI:
    case V2_OP_CMPM:
        compare(cpu, in);
        break;
    case V2_OP_CLR:
    case V2_OP_TST:
    case V2_OP_NOT:
    case V2_OP_NEG:
    case V2_OP_NEGX:
    case V2_OP_NBCD:
    case V2_OP_TAS:
        unary(cpu, in);
        break;
    case V2_OP_MULU:
    case V2_OP_MULS:
    case V2_OP_DIVU:
    case V2_OP_DIVS:
        muldiv(cpu, in);
        break;
    case V2_OP_ASL:
    case V2_OP_ASR:
    case V2_OP_LSL:
    case V2_OP_LSR:
    case V2_OP_ROXL:
    case V2_OP_ROXR:
    case V2_OP_ROL:
    case V2_OP_ROR:
        shift(cpu, in);
        break;
    case V2_OP_BTST:
    case V2_OP_BCHG:
    case V2_OP_BCLR:
    case V2_OP_BSET:
        bit_operation(cpu, in);
        break;

    case V2_OP_EXT: {
        uint32_t *reg = &cpu->d[in->op[0].reg];

        if (size == 2) {
            *reg = (*reg & 0xFFFF0000u) | (sext8(*reg) & 0xFFFFu);
            flags_logic(cpu, 2, *reg);
        } else {
            *reg = sext16(*reg);
            flags_logic(cpu, 4, *reg);
        }
        break;
    }
    case V2_OP_SWAP: {
        uint32_t *reg = &cpu->d[in->op[0].reg];

        *reg = *reg >> 16 | *reg << 16;
        flags_logic(cpu, 4, *reg);
        break;
    }
    case V2_OP_EXG: {
        uint32_t *x = in->op[0].mode == V2_AM_DN ? &cpu->d[in->op[0].reg] : &cpu->a[in->op[0].reg];
        uint32_t *y = in->op[1].mode == V2_AM_DN ? &cpu->d[in->op[1].reg] : &cpu->a[in->op[1].reg];
        const uint32_t t = *x;

        *x = *y;
        *y = t;
        cpu->cycles += 2;
        break;
    }

    case V2_OP_LEA:
        resolve(cpu, &in->op[0], 4, &e);
        cpu->a[in->op[1].reg] = e.addr;
        cpu->cycles += indexed(&in->op[0]) ? 2u : 0u; /* indexed: 12 */
        break;
    case V2_OP_PEA:
        resolve(cpu, &in->op[0], 4, &e);
        v2_m68k_push32(cpu, e.addr);
        cpu->cycles += indexed(&in->op[0]) ? 2u : 0u; /* indexed: 20 */
        break;
    case V2_OP_JMP:
        resolve(cpu, &in->op[0], 4, &e);
        cpu->pc = e.addr;
        cpu->cycles += jump_extra(&in->op[0]);
        break;
    case V2_OP_JSR:
        resolve(cpu, &in->op[0], 4, &e);
        v2_m68k_push32(cpu, next);
        cpu->pc = e.addr;
        cpu->cycles += jump_extra(&in->op[0]);
        break;
    case V2_OP_BRA:
        cpu->pc = in->target;
        cpu->cycles += in->length == 2 ? 6u : 2u; /* 10 */
        break;
    case V2_OP_BSR:
        v2_m68k_push32(cpu, next);
        cpu->pc = in->target;
        cpu->cycles += in->length == 2 ? 6u : 2u; /* 18 */
        break;
    case V2_OP_BCC:
        if (condition(cpu->sr, in->cond)) {
            cpu->pc = in->target;
            cpu->cycles += in->length == 2 ? 6u : 2u; /* taken: 10 */
        } else {
            cpu->cycles += 4; /* not taken: 8, .W 12 */
        }
        break;
    case V2_OP_DBCC:
        if (!condition(cpu->sr, in->cond)) {
            uint32_t *reg = &cpu->d[in->op[0].reg];
            const uint32_t count = (*reg - 1u) & 0xFFFFu;

            *reg = (*reg & 0xFFFF0000u) | count;
            if (count != 0xFFFFu) {
                cpu->pc = in->target;
                cpu->cycles += 2;
            } else {
                cpu->cycles += 6;
            }
        } else {
            cpu->cycles += 4;
        }
        break;
    case V2_OP_SCC: {
        const bool set = condition(cpu->sr, in->cond);

        resolve(cpu, &in->op[0], 1, &e);
        ea_write(cpu, &e, 1, set ? 0xFFu : 0u);
        if (e.kind == K_D) {
            cpu->cycles += set ? 2u : 0u; /* Dn: 4 when false, 6 when true */
        } else {
            cpu->cycles += 4; /* the 68000 reads the operand first: 8 + EA */
        }
        break;
    }
    case V2_OP_RTS:
        cpu->pc = v2_m68k_pop32(cpu);
        cpu->cycles += 4;
        break;
    case V2_OP_RTR: {
        const uint16_t ccr = v2_m68k_pop16(cpu);

        cpu->pc = v2_m68k_pop32(cpu);
        cpu->sr = (uint16_t)((cpu->sr & 0xFF00u) | (ccr & 0x1Fu));
        cpu->cycles += 4;
        break;
    }
    case V2_OP_RTE:
        v2_m68k_return_from_exception(cpu);
        cpu->cycles += 4;
        break;
    case V2_OP_LINK: {
        const unsigned reg = in->op[0].reg;
        const uint32_t old = cpu->a[reg];

        cpu->a[7] -= 4;
        v2_m68k_write32(cpu, cpu->a[7], old);
        cpu->a[reg] = cpu->a[7];
        cpu->a[7] += in->op[1].value;
        break;
    }
    case V2_OP_UNLK: {
        const unsigned reg = in->op[0].reg;

        if (reg == 7) {
            cpu->a[7] = v2_m68k_read32(cpu, cpu->a[7]);
        } else {
            cpu->a[7] = cpu->a[reg];
            cpu->a[reg] = v2_m68k_read32(cpu, cpu->a[7]);
            cpu->a[7] += 4;
        }
        break;
    }

    case V2_OP_TRAP:
        v2_m68k_exception(cpu, V2_VEC_TRAP + (in->op[0].value & 15u), next);
        break;
    case V2_OP_TRAPV:
        if (cpu->sr & V2_SR_V) {
            v2_m68k_exception(cpu, V2_VEC_TRAPV, next);
        }
        break;
    case V2_OP_CHK: {
        int32_t bound;
        int32_t value;

        resolve(cpu, &in->op[0], 2, &e);
        bound = (int16_t)(uint16_t)ea_read(cpu, &e, 2);
        value = (int16_t)(uint16_t)cpu->d[in->op[1].reg];
        cpu->cycles += 6;
        if (value < 0) {
            cpu->sr |= V2_SR_N;
            v2_m68k_exception(cpu, V2_VEC_CHK, next);
        } else if (value > bound) {
            cpu->sr &= (uint16_t)~V2_SR_N;
            v2_m68k_exception(cpu, V2_VEC_CHK, next);
        }
        break;
    }
    case V2_OP_NOP:
        break;
    case V2_OP_STOP:
        v2_m68k_set_sr(cpu, (uint16_t)in->op[0].value);
        cpu->stopped = true;
        break;
    case V2_OP_RESET:
        if (cpu->bus.reset != NULL) {
            cpu->bus.reset(cpu->bus.context);
        }
        cpu->cycles += 128; /* 132 */
        break;
    case V2_OP_ILLEGAL:
        v2_m68k_exception(cpu, V2_VEC_ILLEGAL, in->pc);
        break;
    case V2_OP_LINEA:
        v2_m68k_exception(cpu, V2_VEC_LINE_A, in->pc);
        break;
    case V2_OP_LINEF:
        v2_m68k_exception(cpu, V2_VEC_LINE_F, in->pc);
        break;
    default:
        v2_m68k_exception(cpu, V2_VEC_ILLEGAL, in->pc);
        break;
    }
}

/* Decoded instruction at pc, from the cache when memory still holds the same bytes. */
static const v2_m68k_insn *decode_at(v2_m68k_cpu *cpu, uint32_t pc, bool *valid)
{
    struct v2_m68k_internal *in = cpu->internal;
    cache_entry *entry = &in->cache[(pc >> 1) & (CACHE_SIZE - 1u)];
    uint8_t bytes[V2_M68K_MAX_LENGTH];
    const size_t available = cpu->bus.fetch(cpu->bus.context, pc, bytes, sizeof bytes);

    if (entry->pc == pc && available >= entry->insn.length &&
        memcmp(entry->bytes, bytes, entry->insn.length) == 0) {
        ++in->hits;
        *valid = entry->valid != 0;
        return &entry->insn;
    }
    ++in->misses;
    if (available < sizeof bytes) {
        memset(bytes + available, 0, sizeof bytes - available);
    }
    entry->valid = v2_m68k_decode(bytes, available, pc, &entry->insn) ? 1 : 0;
    memcpy(entry->bytes, bytes, sizeof bytes);
    entry->pc = pc;
    *valid = entry->valid != 0;
    return &entry->insn;
}

static void step(v2_m68k_cpu *cpu)
{
    const uint32_t pc = cpu->pc & V2_M68K_ADDRESS_MASK;
    const bool tracing = (cpu->sr & V2_SR_T) != 0;
    const v2_m68k_insn *insn;
    bool valid;

    cpu->pc = pc;
    cpu->last_pc = pc;
    if (pc & 1u) {
        access_fault(cpu, V2_VEC_ADDRESS_ERROR, pc, false, true);
        return;
    }
    if (pc >= cpu->hook_start && pc < cpu->hook_end && cpu->hook != NULL) {
        if (!cpu->hook(cpu->hook_context, cpu, pc)) {
            halt(cpu);
        }
        return;
    }
    for (unsigned i = 0; i < cpu->watch_count; ++i) {
        if (cpu->watch[i] == pc && cpu->watcher != NULL) {
            cpu->watcher(cpu->watch_context, cpu, pc);
            if (cpu->pc != pc || cpu->halted) {
                return; /* the watcher redirected execution */
            }
            break;
        }
    }
    if (cpu->exec_map != NULL) {
        cpu->exec_map[pc >> 4] |= (uint8_t)(1u << ((pc >> 1) & 7u));
    }
    insn = decode_at(cpu, pc, &valid);
    cpu->internal->opcode = insn->opcode;
    cpu->history[cpu->instructions % V2_M68K_HISTORY] = pc;
    ++cpu->instructions;
    if (!valid) {
        cpu->cycles += 4;
        v2_m68k_exception(cpu, V2_VEC_ILLEGAL, pc);
        return;
    }
    if (insn->privileged && (cpu->sr & V2_SR_S) == 0) {
        cpu->cycles += 4;
        v2_m68k_exception(cpu, V2_VEC_PRIVILEGE, pc);
        return;
    }
    execute(cpu, insn);
    if (tracing && !cpu->halted) {
        exception_timed(cpu, V2_VEC_TRACE, cpu->pc, 14); /* 34 */
    }
}

uint64_t v2_m68k_run(v2_m68k_cpu *cpu, uint64_t cycles)
{
    struct v2_m68k_internal *in = cpu->internal;
    const uint64_t start = cpu->cycles;
    const uint64_t end = start + cycles;

    cpu->yield = false;
    cpu->run_end = end;
    if (cpu->halted) {
        return 0;
    }
    in->abort_armed = true;
    if (setjmp(in->abort) != 0) {
        /* An access fault or a halt ended the instruction; the exception is set up. */
        in->group0 = false;
    }
    while (!cpu->halted && !cpu->yield && cpu->cycles < end) {
        if (cpu->irq_level != 0 && check_interrupts(cpu)) {
            continue;
        }
        if (cpu->stopped) {
            cpu->cycles = end;
            break;
        }
        step(cpu);
    }
    in->abort_armed = false;
    return cpu->cycles - start;
}

/* ---------------------------------------------------------------------------------------------
 * Life cycle
 */

bool v2_m68k_init(v2_m68k_cpu *cpu, const v2_m68k_bus *bus)
{
    memset(cpu, 0, sizeof *cpu);
    cpu->internal = calloc(1, sizeof *cpu->internal);
    if (cpu->internal == NULL) {
        return false;
    }
    for (unsigned i = 0; i < CACHE_SIZE; ++i) {
        cpu->internal->cache[i].pc = 1;
    }
    cpu->bus = *bus;
    cpu->sr = V2_SR_S | V2_SR_IPL;
    return true;
}

void v2_m68k_free(v2_m68k_cpu *cpu)
{
    free(cpu->internal);
    cpu->internal = NULL;
}

void v2_m68k_reset(v2_m68k_cpu *cpu)
{
    cpu->sr = V2_SR_S | V2_SR_IPL;
    cpu->stopped = false;
    cpu->halted = false;
    cpu->a[7] = v2_m68k_read32(cpu, 0);
    cpu->pc = v2_m68k_read32(cpu, 4);
    cpu->cycles += 40;
}

void v2_m68k_cache_stats(const v2_m68k_cpu *cpu, uint64_t *hits, uint64_t *misses)
{
    *hits = cpu->internal->hits;
    *misses = cpu->internal->misses;
}
