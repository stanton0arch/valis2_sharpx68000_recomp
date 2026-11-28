/*
 * 68000 arithmetic, condition codes and data-dependent timings, shared by the
 * interpreter and by the native code generated from the game's programs.
 *
 * Both execute an instruction with the same functions, so that the flags and
 * the cycle counts they produce cannot drift apart. Everything is inline:
 * with constant sizes and condition numbers, the compiler reduces a call to
 * the few operations the instruction needs.
 *
 * Semantics follow the M68000 Programmer's Reference Manual (MC68000 column).
 * Where the manual leaves flags undefined (BCD V and N, division overflow N
 * and Z), the values a real 68000 produces as commonly documented are used.
 */
#ifndef V2_M68K_M68K_ALU_H
#define V2_M68K_M68K_ALU_H

#include <stdbool.h>
#include <stdint.h>

#include "m68k/m68k_cpu.h"

static inline uint32_t v2_alu_mask(unsigned size)
{
    return size == 1 ? 0xFFu : (size == 2 ? 0xFFFFu : 0xFFFFFFFFu);
}

static inline uint32_t v2_alu_msb(unsigned size)
{
    return size == 1 ? 0x80u : (size == 2 ? 0x8000u : 0x80000000u);
}

static inline uint32_t v2_alu_sext8(uint32_t v)
{
    return (uint32_t)(int32_t)(int8_t)(uint8_t)v;
}

static inline uint32_t v2_alu_sext16(uint32_t v)
{
    return (uint32_t)(int32_t)(int16_t)(uint16_t)v;
}

static inline uint32_t v2_alu_x(const v2_m68k_cpu *cpu)
{
    return (cpu->sr & V2_SR_X) ? 1u : 0u;
}

/* N and Z from the result, V and C cleared (logic operations, moves, tests). */
static inline void v2_alu_logic(v2_m68k_cpu *cpu, unsigned size, uint32_t r)
{
    uint16_t sr = (uint16_t)(cpu->sr & ~(V2_SR_N | V2_SR_Z | V2_SR_V | V2_SR_C));

    r &= v2_alu_mask(size);
    if (r == 0) {
        sr |= V2_SR_Z;
    }
    if (r & v2_alu_msb(size)) {
        sr |= V2_SR_N;
    }
    cpu->sr = sr;
}

/* d + s + x. extended: ADDX rules for Z (cleared when non-zero, unchanged otherwise). */
static inline uint32_t v2_alu_add(v2_m68k_cpu *cpu, unsigned size, uint32_t s, uint32_t d,
                                  uint32_t x, bool extended)
{
    const uint32_t mask = v2_alu_mask(size);
    const uint32_t msb = v2_alu_msb(size);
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
static inline uint32_t v2_alu_sub(v2_m68k_cpu *cpu, unsigned size, uint32_t s, uint32_t d,
                                  uint32_t x, bool extended, bool compare)
{
    const uint32_t mask = v2_alu_mask(size);
    const uint32_t msb = v2_alu_msb(size);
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

/* BCD addition dst + src + X; V and N follow the usual 68000 behaviour. */
static inline uint32_t v2_alu_abcd(v2_m68k_cpu *cpu, uint32_t src, uint32_t dst)
{
    uint32_t r = (src & 0x0Fu) + (dst & 0x0Fu) + v2_alu_x(cpu);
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
static inline uint32_t v2_alu_sbcd(v2_m68k_cpu *cpu, uint32_t src, uint32_t dst)
{
    uint32_t r = (dst & 0x0Fu) - (src & 0x0Fu) - v2_alu_x(cpu);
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
static inline uint32_t v2_alu_nbcd(v2_m68k_cpu *cpu, uint32_t dst)
{
    uint32_t r = (0x9Au - (dst & 0xFFu) - v2_alu_x(cpu)) & 0xFFu;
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

/* Shifts and rotates (mnemonic V2_OP_ASL ... V2_OP_ROR) by count (0-63). */
static inline uint32_t v2_alu_shift(v2_m68k_cpu *cpu, unsigned mnemonic, unsigned size,
                                    uint32_t value, unsigned count)
{
    const uint32_t mask = v2_alu_mask(size);
    const uint32_t msb = v2_alu_msb(size);
    uint32_t v = value & mask;
    uint32_t x = v2_alu_x(cpu);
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

/* Condition cond (0 = T ... 15 = LE) of Bcc, DBcc and Scc. */
static inline bool v2_alu_condition(uint16_t sr, unsigned cond)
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

/*
 * Execution times without the effective address, opcode fetch included.
 * MULU: 38 + 2n, n the number of ones in the source; MULS: 38 + 2n, n the
 * number of 01 or 10 pairs in the source with a zero appended below it.
 */
static inline unsigned v2_alu_mul_cycles(bool is_signed, uint16_t source)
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
static inline unsigned v2_alu_divu_cycles(uint32_t dividend, uint16_t divisor)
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

static inline unsigned v2_alu_divs_cycles(int32_t dividend, int16_t divisor)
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

/*
 * Internal time of JMP and JSR by addressing mode, beyond the words fetched:
 * JMP takes 8 with (An), 10 with d16(An), (xxx).W or d16(PC), 12 with (xxx).L
 * and 14 indexed; JSR 8 more for the return address.
 */
static inline unsigned v2_alu_jump_extra(unsigned mode)
{
    switch (mode) {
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

#endif
