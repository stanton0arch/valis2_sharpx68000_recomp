/*
 * Motorola 68000 instruction decoder.
 *
 * The decoding follows the opcode map of the M68000 Programmer's Reference
 * Manual, line by line (bits 15-12 of the operation word). Each line function
 * fills the instruction or returns false for an undefined encoding.
 */
#include "m68k/m68k.h"

#include <string.h>

#include "base/bytes.h"

/* Addressing mode classes, as sets of mode indexes (see ea_index()). */
enum {
    EA_DN = 1u << 0,
    EA_AN = 1u << 1,
    EA_IND = 1u << 2,
    EA_POST = 1u << 3,
    EA_PRE = 1u << 4,
    EA_DISP = 1u << 5,
    EA_INDEX = 1u << 6,
    EA_ABSW = 1u << 7,
    EA_ABSL = 1u << 8,
    EA_PCDISP = 1u << 9,
    EA_PCINDEX = 1u << 10,
    EA_IMM = 1u << 11,

    EA_ALL = 0xFFF,
    EA_DATA = EA_ALL & ~EA_AN,
    EA_MEMORY = EA_ALL & ~(EA_DN | EA_AN),
    EA_CONTROL = EA_IND | EA_DISP | EA_INDEX | EA_ABSW | EA_ABSL | EA_PCDISP | EA_PCINDEX,
    EA_ALTERABLE = EA_DN | EA_AN | EA_IND | EA_POST | EA_PRE | EA_DISP | EA_INDEX | EA_ABSW |
        EA_ABSL,
    EA_DATA_ALT = EA_ALTERABLE & ~EA_AN,
    EA_MEM_ALT = EA_ALTERABLE & ~(EA_DN | EA_AN),
    EA_CONTROL_ALT = EA_CONTROL & EA_ALTERABLE
};

typedef struct decoder {
    const uint8_t *code;
    size_t available;
    uint32_t pc;
    unsigned offset; /* bytes consumed so far */
    v2_m68k_insn *insn;
} decoder;

static bool fetch16(decoder *d, uint16_t *value)
{
    if (d->offset + 2 > d->available || d->offset + 2 > V2_M68K_MAX_LENGTH) {
        return false;
    }
    *value = v2_read_be16(d->code + d->offset);
    d->offset += 2;
    return true;
}

static bool fetch32(decoder *d, uint32_t *value)
{
    uint16_t high;
    uint16_t low;

    if (!fetch16(d, &high) || !fetch16(d, &low)) {
        return false;
    }
    *value = (uint32_t)high << 16 | low;
    return true;
}

/* Address of the next extension word, the base of PC-relative modes. */
static uint32_t extension_pc(const decoder *d)
{
    return d->pc + d->offset;
}

static v2_m68k_operand *next_operand(decoder *d)
{
    v2_m68k_operand *o = &d->insn->op[d->insn->operand_count++];

    memset(o, 0, sizeof *o);
    return o;
}

static void add_reg(decoder *d, v2_m68k_mode mode, unsigned reg, unsigned access)
{
    v2_m68k_operand *o = next_operand(d);

    o->mode = (uint8_t)mode;
    o->reg = (uint8_t)reg;
    o->access = (uint8_t)access;
}

static void add_special(decoder *d, v2_m68k_mode mode, unsigned access)
{
    v2_m68k_operand *o = next_operand(d);

    o->mode = (uint8_t)mode;
    o->access = (uint8_t)access;
}

/* Immediate held in the operation word (quick values, shift counts, trap numbers). */
static void add_immediate(decoder *d, uint32_t value)
{
    v2_m68k_operand *o = next_operand(d);

    o->mode = V2_AM_IMM;
    o->access = V2_ACC_READ;
    o->value = value;
}

/* Immediate read from the extension words that start at offset ext. */
static void add_extension_immediate(decoder *d, uint32_t value, unsigned ext)
{
    add_immediate(d, value);
    d->insn->op[d->insn->operand_count - 1].ext = (uint8_t)ext;
}

/* Branch target; a 16-bit displacement, when there is one, is the last word read. */
static void add_target(decoder *d, uint32_t target)
{
    v2_m68k_operand *o = next_operand(d);

    o->mode = V2_AM_TARGET;
    o->value = target & V2_M68K_ADDRESS_MASK;
    o->ext = (uint8_t)(d->offset > 2 ? d->offset - 2 : 0);
    d->insn->target = o->value;
    d->insn->has_target = true;
}

/* Mode index 0-11 of an effective address field, or -1 for the undefined mode 7 values. */
static int ea_index(unsigned mode, unsigned reg)
{
    if (mode < 7) {
        return (int)mode;
    }
    return reg <= 4 ? (int)(7 + reg) : -1;
}

/* Reads an immediate of the given size; byte immediates occupy a whole word. */
static bool fetch_immediate(decoder *d, unsigned size, uint32_t *value)
{
    uint16_t word;

    switch (size) {
    case V2_SIZE_B:
        if (!fetch16(d, &word)) {
            return false;
        }
        if ((word & 0xFF00) != 0) {
            d->insn->noncanonical = true;
        }
        *value = word & 0xFFu;
        return true;
    case V2_SIZE_W:
        if (!fetch16(d, &word)) {
            return false;
        }
        *value = word;
        return true;
    case V2_SIZE_L:
        return fetch32(d, value);
    default:
        return false;
    }
}

static bool fetch_index_word(decoder *d, v2_m68k_operand *o)
{
    uint16_t word;

    if (!fetch16(d, &word)) {
        return false;
    }
    o->index = (uint8_t)((word >> 12) & 0xF);
    o->index_long = (uint8_t)((word >> 11) & 1);
    o->disp = (int8_t)(word & 0xFF);
    if ((word & 0x0700) != 0) {
        /* Scale and full-format bits: ignored by the 68000. */
        d->insn->noncanonical = true;
    }
    return true;
}

/* Decodes an effective address field into a new operand. */
static bool decode_ea(decoder *d, unsigned mode, unsigned reg, unsigned size, unsigned allowed,
                      unsigned access)
{
    const int index = ea_index(mode, reg);
    v2_m68k_operand *o;
    uint16_t word;

    if (index < 0 || (allowed & (1u << index)) == 0) {
        return false;
    }
    o = next_operand(d);
    o->reg = (uint8_t)reg;
    o->access = (uint8_t)access;
    if (index >= 5) {
        o->ext = (uint8_t)d->offset; /* every mode from d16(An) on has extension words */
    }
    switch (index) {
    case 0:
        o->mode = V2_AM_DN;
        return true;
    case 1:
        o->mode = V2_AM_AN;
        return true;
    case 2:
        o->mode = V2_AM_AN_IND;
        return true;
    case 3:
        o->mode = V2_AM_AN_POST;
        return true;
    case 4:
        o->mode = V2_AM_AN_PRE;
        return true;
    case 5:
        o->mode = V2_AM_AN_DISP;
        if (!fetch16(d, &word)) {
            return false;
        }
        o->disp = (int16_t)word;
        return true;
    case 6:
        o->mode = V2_AM_AN_INDEX;
        return fetch_index_word(d, o);
    case 7:
        o->mode = V2_AM_ABS_W;
        o->reg = 0;
        if (!fetch16(d, &word)) {
            return false;
        }
        o->value = (uint32_t)(int32_t)(int16_t)word;
        return true;
    case 8:
        o->mode = V2_AM_ABS_L;
        o->reg = 0;
        return fetch32(d, &o->value);
    case 9: {
        const uint32_t base = extension_pc(d);

        o->mode = V2_AM_PC_DISP;
        o->reg = 0;
        if (!fetch16(d, &word)) {
            return false;
        }
        o->disp = (int16_t)word;
        o->value = base + (uint32_t)o->disp;
        return true;
    }
    case 10: {
        const uint32_t base = extension_pc(d);

        o->mode = V2_AM_PC_INDEX;
        o->reg = 0;
        if (!fetch_index_word(d, o)) {
            return false;
        }
        o->value = base + (uint32_t)o->disp;
        return true;
    }
    case 11:
        o->mode = V2_AM_IMM;
        o->reg = 0;
        return fetch_immediate(d, size, &o->value);
    default:
        return false;
    }
}

/* Size field of bits 7-6: 00 byte, 01 word, 10 long, 11 none. */
static unsigned size_field(unsigned bits)
{
    static const unsigned sizes[4] = {V2_SIZE_B, V2_SIZE_W, V2_SIZE_L, V2_SIZE_NONE};

    return sizes[bits & 3];
}

static bool set_op(decoder *d, v2_m68k_mnemonic mnemonic, unsigned size)
{
    d->insn->mnemonic = (uint8_t)mnemonic;
    d->insn->size = (uint8_t)size;
    return true;
}

/* MOVEM register list word; the predecrement form stores it in reverse order. */
static uint16_t reverse16(uint16_t value)
{
    uint16_t result = 0;

    for (unsigned i = 0; i < 16; ++i) {
        if (value & (1u << i)) {
            result |= (uint16_t)(1u << (15 - i));
        }
    }
    return result;
}

/* ---------------------------------------------------------------------------------------------
 * Line 0000: bit operations, MOVEP, immediate operations
 */

static bool decode_line0(decoder *d, unsigned op)
{
    const unsigned mode = (op >> 3) & 7;
    const unsigned reg = op & 7;
    const unsigned type = (op >> 6) & 3;
    static const v2_m68k_mnemonic bit_ops[4] = {V2_OP_BTST, V2_OP_BCHG, V2_OP_BCLR, V2_OP_BSET};

    if (op & 0x0100) {
        const unsigned dn = (op >> 9) & 7;

        if (mode == 1) {
            v2_m68k_operand *o;
            uint16_t word;

            set_op(d, V2_OP_MOVEP, (op & 0x40) ? V2_SIZE_L : V2_SIZE_W);
            if (op & 0x80) {
                add_reg(d, V2_AM_DN, dn, V2_ACC_READ);
            }
            o = next_operand(d);
            o->mode = V2_AM_AN_DISP;
            o->reg = (uint8_t)reg;
            o->access = (op & 0x80) ? V2_ACC_WRITE : V2_ACC_READ;
            o->ext = (uint8_t)d->offset;
            if (!fetch16(d, &word)) {
                return false;
            }
            o->disp = (int16_t)word;
            if (!(op & 0x80)) {
                add_reg(d, V2_AM_DN, dn, V2_ACC_WRITE);
            }
            return true;
        }
        set_op(d, bit_ops[type], mode == 0 ? V2_SIZE_L : V2_SIZE_B);
        add_reg(d, V2_AM_DN, dn, V2_ACC_READ);
        return decode_ea(d, mode, reg, V2_SIZE_B, type == 0 ? EA_DATA : EA_DATA_ALT,
                         type == 0 ? V2_ACC_READ : V2_ACC_RW);
    }

    switch ((op >> 9) & 7) {
    case 4: {
        /* Static bit operation: the bit number follows in the low byte of a word. */
        uint16_t word;

        set_op(d, bit_ops[type], mode == 0 ? V2_SIZE_L : V2_SIZE_B);
        if (!fetch16(d, &word)) {
            return false;
        }
        if ((word & 0xFF00) != 0) {
            d->insn->noncanonical = true;
        }
        add_extension_immediate(d, word & 0xFFu, 2);
        return decode_ea(d, mode, reg, V2_SIZE_B, type == 0 ? (EA_DATA & ~EA_IMM) : EA_DATA_ALT,
                         type == 0 ? V2_ACC_READ : V2_ACC_RW);
    }
    case 7:
        return false; /* MOVES (68010) */
    default:
        break;
    }

    {
        static const v2_m68k_mnemonic imm_ops[8] = {V2_OP_ORI,  V2_OP_ANDI,    V2_OP_SUBI,
                                                    V2_OP_ADDI, V2_OP_INVALID, V2_OP_EORI,
                                                    V2_OP_CMPI, V2_OP_INVALID};
        const v2_m68k_mnemonic mnemonic = imm_ops[(op >> 9) & 7];
        const unsigned size = size_field(type);
        uint32_t value;

        if (size == V2_SIZE_NONE) {
            return false;
        }
        if (mode == 7 && reg == 4) {
            /* ORI, ANDI and EORI to CCR (byte) or SR (word). */
            if (mnemonic != V2_OP_ORI && mnemonic != V2_OP_ANDI && mnemonic != V2_OP_EORI) {
                return false;
            }
            if (size == V2_SIZE_L) {
                return false;
            }
            set_op(d, mnemonic, size);
            if (!fetch_immediate(d, size, &value)) {
                return false;
            }
            add_extension_immediate(d, value, 2);
            add_special(d, size == V2_SIZE_B ? V2_AM_CCR : V2_AM_SR, V2_ACC_RW);
            d->insn->privileged = size == V2_SIZE_W;
            return true;
        }
        set_op(d, mnemonic, size);
        if (!fetch_immediate(d, size, &value)) {
            return false;
        }
        add_extension_immediate(d, value, 2);
        return decode_ea(d, mode, reg, size, EA_DATA_ALT,
                         mnemonic == V2_OP_CMPI ? V2_ACC_READ : V2_ACC_RW);
    }
}

/* ---------------------------------------------------------------------------------------------
 * Lines 0001, 0010, 0011: MOVE and MOVEA
 */

static bool decode_move(decoder *d, unsigned op)
{
    const unsigned line = op >> 12;
    const unsigned size = line == 1 ? V2_SIZE_B : (line == 3 ? V2_SIZE_W : V2_SIZE_L);
    const unsigned dst_mode = (op >> 6) & 7;
    const unsigned dst_reg = (op >> 9) & 7;

    if (dst_mode == 1) {
        if (size == V2_SIZE_B) {
            return false;
        }
        set_op(d, V2_OP_MOVEA, size);
        if (!decode_ea(d, (op >> 3) & 7, op & 7, size, EA_ALL, V2_ACC_READ)) {
            return false;
        }
        add_reg(d, V2_AM_AN, dst_reg, V2_ACC_WRITE);
        return true;
    }
    set_op(d, V2_OP_MOVE, size);
    if (!decode_ea(d, (op >> 3) & 7, op & 7, size, size == V2_SIZE_B ? EA_ALL & ~EA_AN : EA_ALL,
                   V2_ACC_READ)) {
        return false;
    }
    return decode_ea(d, dst_mode, dst_reg, size, EA_DATA_ALT, V2_ACC_WRITE);
}

/* ---------------------------------------------------------------------------------------------
 * Line 0100: miscellaneous
 */

static bool decode_movem(decoder *d, unsigned op, bool to_registers)
{
    const unsigned mode = (op >> 3) & 7;
    const unsigned size = (op & 0x40) ? V2_SIZE_L : V2_SIZE_W;
    uint16_t mask;
    v2_m68k_operand *list;

    set_op(d, V2_OP_MOVEM, size);
    if (!fetch16(d, &mask)) {
        return false;
    }
    if (mask == 0) {
        d->insn->noncanonical = true;
    }
    if (to_registers) {
        if (!decode_ea(d, mode, op & 7, size, EA_CONTROL | EA_POST, V2_ACC_READ)) {
            return false;
        }
        list = next_operand(d);
        list->mode = V2_AM_REGLIST;
        list->access = V2_ACC_WRITE;
        list->ext = 2; /* the register mask precedes the address's extension words */
        list->value = mask;
        return true;
    }
    list = next_operand(d);
    list->mode = V2_AM_REGLIST;
    list->access = V2_ACC_READ;
    list->ext = 2;
    list->value = (mode == 4) ? reverse16(mask) : mask;
    return decode_ea(d, mode, op & 7, size, EA_CONTROL_ALT | EA_PRE, V2_ACC_WRITE);
}

static bool decode_line4_4e(decoder *d, unsigned op)
{
    const unsigned reg = op & 7;
    uint16_t word;

    if ((op & 0xFFF0) == 0x4E40) {
        set_op(d, V2_OP_TRAP, V2_SIZE_NONE);
        add_immediate(d, op & 0xF);
        return true;
    }
    switch (op & 0xFFF8) {
    case 0x4E50:
        set_op(d, V2_OP_LINK, V2_SIZE_NONE);
        add_reg(d, V2_AM_AN, reg, V2_ACC_RW);
        if (!fetch16(d, &word)) {
            return false;
        }
        add_extension_immediate(d, (uint32_t)(int32_t)(int16_t)word, 2);
        return true;
    case 0x4E58:
        set_op(d, V2_OP_UNLK, V2_SIZE_NONE);
        add_reg(d, V2_AM_AN, reg, V2_ACC_RW);
        return true;
    case 0x4E60:
        set_op(d, V2_OP_MOVE, V2_SIZE_L);
        add_reg(d, V2_AM_AN, reg, V2_ACC_READ);
        add_special(d, V2_AM_USP, V2_ACC_WRITE);
        d->insn->privileged = true;
        return true;
    case 0x4E68:
        set_op(d, V2_OP_MOVE, V2_SIZE_L);
        add_special(d, V2_AM_USP, V2_ACC_READ);
        add_reg(d, V2_AM_AN, reg, V2_ACC_WRITE);
        d->insn->privileged = true;
        return true;
    default:
        break;
    }
    switch (op) {
    case 0x4E70:
        d->insn->privileged = true;
        return set_op(d, V2_OP_RESET, V2_SIZE_NONE);
    case 0x4E71:
        return set_op(d, V2_OP_NOP, V2_SIZE_NONE);
    case 0x4E72:
        set_op(d, V2_OP_STOP, V2_SIZE_NONE);
        d->insn->privileged = true;
        if (!fetch16(d, &word)) {
            return false;
        }
        add_extension_immediate(d, word, 2);
        return true;
    case 0x4E73:
        d->insn->privileged = true;
        return set_op(d, V2_OP_RTE, V2_SIZE_NONE);
    case 0x4E75:
        return set_op(d, V2_OP_RTS, V2_SIZE_NONE);
    case 0x4E76:
        return set_op(d, V2_OP_TRAPV, V2_SIZE_NONE);
    case 0x4E77:
        return set_op(d, V2_OP_RTR, V2_SIZE_NONE);
    default:
        return false; /* RTD, MOVEC (68010) and undefined values */
    }
}

static bool decode_line4(decoder *d, unsigned op)
{
    const unsigned mode = (op >> 3) & 7;
    const unsigned reg = op & 7;
    const unsigned type = (op >> 6) & 3;
    const unsigned size = size_field(type);

    if (op & 0x0100) {
        const unsigned an = (op >> 9) & 7;

        if (type == 3) {
            set_op(d, V2_OP_LEA, V2_SIZE_L);
            if (!decode_ea(d, mode, reg, V2_SIZE_L, EA_CONTROL, V2_ACC_NONE)) {
                return false;
            }
            add_reg(d, V2_AM_AN, an, V2_ACC_WRITE);
            return true;
        }
        if (type == 2) {
            set_op(d, V2_OP_CHK, V2_SIZE_W);
            if (!decode_ea(d, mode, reg, V2_SIZE_W, EA_DATA, V2_ACC_READ)) {
                return false;
            }
            add_reg(d, V2_AM_DN, an, V2_ACC_READ);
            return true;
        }
        return false; /* CHK.L (68020) */
    }

    switch ((op >> 8) & 0xF) {
    case 0x0:
        if (type == 3) {
            set_op(d, V2_OP_MOVE, V2_SIZE_W);
            add_special(d, V2_AM_SR, V2_ACC_READ);
            return decode_ea(d, mode, reg, V2_SIZE_W, EA_DATA_ALT, V2_ACC_WRITE);
        }
        set_op(d, V2_OP_NEGX, size);
        return decode_ea(d, mode, reg, size, EA_DATA_ALT, V2_ACC_RW);
    case 0x2:
        if (type == 3) {
            return false; /* MOVE from CCR (68010) */
        }
        set_op(d, V2_OP_CLR, size);
        return decode_ea(d, mode, reg, size, EA_DATA_ALT, V2_ACC_WRITE);
    case 0x4:
        if (type == 3) {
            set_op(d, V2_OP_MOVE, V2_SIZE_W);
            if (!decode_ea(d, mode, reg, V2_SIZE_W, EA_DATA, V2_ACC_READ)) {
                return false;
            }
            add_special(d, V2_AM_CCR, V2_ACC_WRITE);
            return true;
        }
        set_op(d, V2_OP_NEG, size);
        return decode_ea(d, mode, reg, size, EA_DATA_ALT, V2_ACC_RW);
    case 0x6:
        if (type == 3) {
            set_op(d, V2_OP_MOVE, V2_SIZE_W);
            d->insn->privileged = true;
            if (!decode_ea(d, mode, reg, V2_SIZE_W, EA_DATA, V2_ACC_READ)) {
                return false;
            }
            add_special(d, V2_AM_SR, V2_ACC_WRITE);
            return true;
        }
        set_op(d, V2_OP_NOT, size);
        return decode_ea(d, mode, reg, size, EA_DATA_ALT, V2_ACC_RW);
    case 0x8:
        switch (type) {
        case 0:
            set_op(d, V2_OP_NBCD, V2_SIZE_B);
            return decode_ea(d, mode, reg, V2_SIZE_B, EA_DATA_ALT, V2_ACC_RW);
        case 1:
            if (mode == 0) {
                set_op(d, V2_OP_SWAP, V2_SIZE_NONE);
                add_reg(d, V2_AM_DN, reg, V2_ACC_RW);
                return true;
            }
            set_op(d, V2_OP_PEA, V2_SIZE_L);
            return decode_ea(d, mode, reg, V2_SIZE_L, EA_CONTROL, V2_ACC_NONE);
        default:
            if (mode == 0) {
                set_op(d, V2_OP_EXT, type == 2 ? V2_SIZE_W : V2_SIZE_L);
                add_reg(d, V2_AM_DN, reg, V2_ACC_RW);
                return true;
            }
            return decode_movem(d, op, false);
        }
    case 0xA:
        if (op == 0x4AFC) {
            return set_op(d, V2_OP_ILLEGAL, V2_SIZE_NONE);
        }
        if (type == 3) {
            set_op(d, V2_OP_TAS, V2_SIZE_B);
            return decode_ea(d, mode, reg, V2_SIZE_B, EA_DATA_ALT, V2_ACC_RW);
        }
        set_op(d, V2_OP_TST, size);
        return decode_ea(d, mode, reg, size, EA_DATA_ALT, V2_ACC_READ);
    case 0xC:
        if (type < 2) {
            return false; /* MULx.L, DIVx.L (68020) */
        }
        return decode_movem(d, op, true);
    case 0xE:
        switch (type) {
        case 1:
            return decode_line4_4e(d, op);
        case 2:
            set_op(d, V2_OP_JSR, V2_SIZE_NONE);
            return decode_ea(d, mode, reg, V2_SIZE_L, EA_CONTROL, V2_ACC_NONE);
        case 3:
            set_op(d, V2_OP_JMP, V2_SIZE_NONE);
            return decode_ea(d, mode, reg, V2_SIZE_L, EA_CONTROL, V2_ACC_NONE);
        default:
            return false;
        }
    default:
        return false;
    }
}

/* ---------------------------------------------------------------------------------------------
 * Line 0101: ADDQ, SUBQ, Scc, DBcc
 */

static bool decode_line5(decoder *d, unsigned op)
{
    const unsigned mode = (op >> 3) & 7;
    const unsigned reg = op & 7;
    const unsigned size = size_field(op >> 6);

    if (size == V2_SIZE_NONE) {
        d->insn->cond = (uint8_t)((op >> 8) & 0xF);
        if (mode == 1) {
            uint16_t word;
            uint32_t base;

            set_op(d, V2_OP_DBCC, V2_SIZE_NONE);
            add_reg(d, V2_AM_DN, reg, V2_ACC_RW);
            base = extension_pc(d);
            if (!fetch16(d, &word) || (word & 1u) != 0) {
                return false;
            }
            add_target(d, base + (uint32_t)(int32_t)(int16_t)word);
            return true;
        }
        set_op(d, V2_OP_SCC, V2_SIZE_B);
        return decode_ea(d, mode, reg, V2_SIZE_B, EA_DATA_ALT, V2_ACC_WRITE);
    }
    {
        const unsigned data = (op >> 9) & 7;

        set_op(d, (op & 0x0100) ? V2_OP_SUBQ : V2_OP_ADDQ, size);
        add_immediate(d, data == 0 ? 8u : data);
        return decode_ea(d, mode, reg, size,
                         size == V2_SIZE_B ? EA_ALTERABLE & ~EA_AN : EA_ALTERABLE, V2_ACC_RW);
    }
}

/* ---------------------------------------------------------------------------------------------
 * Line 0110: BRA, BSR, Bcc
 */

static bool decode_line6(decoder *d, unsigned op)
{
    const unsigned cond = (op >> 8) & 0xF;
    const unsigned disp8 = op & 0xFF;
    const uint32_t base = d->pc + 2;
    uint32_t target;
    unsigned size;

    if (disp8 == 0) {
        uint16_t word;

        if (!fetch16(d, &word)) {
            return false;
        }
        target = base + (uint32_t)(int32_t)(int16_t)word;
        size = V2_SIZE_W;
    } else if (disp8 == 0xFF) {
        return false; /* 32-bit displacement (68020) */
    } else {
        target = base + (uint32_t)(int32_t)(int8_t)disp8;
        size = V2_SIZE_B;
    }
    if ((target & 1u) != 0) {
        return false; /* would raise an address error */
    }
    d->insn->cond = (uint8_t)cond;
    set_op(d, cond == 0 ? V2_OP_BRA : (cond == 1 ? V2_OP_BSR : V2_OP_BCC), size);
    add_target(d, target);
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * Lines 1000 to 1110
 */

static bool decode_line7(decoder *d, unsigned op)
{
    if (op & 0x0100) {
        return false;
    }
    set_op(d, V2_OP_MOVEQ, V2_SIZE_L);
    add_immediate(d, (uint32_t)(int32_t)(int8_t)(op & 0xFF));
    add_reg(d, V2_AM_DN, (op >> 9) & 7, V2_ACC_WRITE);
    return true;
}

/* ABCD, SBCD, ADDX, SUBX: register or predecrement pairs. */
static bool decode_pair(decoder *d, unsigned op, v2_m68k_mnemonic mnemonic, unsigned size)
{
    const unsigned rx = (op >> 9) & 7;
    const unsigned ry = op & 7;
    const v2_m68k_mode mode = (op & 0x08) ? V2_AM_AN_PRE : V2_AM_DN;

    set_op(d, mnemonic, size);
    add_reg(d, mode, ry, V2_ACC_READ);
    add_reg(d, mode, rx, V2_ACC_RW);
    return true;
}

/* OR and AND share their layout. */
static bool decode_logical(decoder *d, unsigned op, v2_m68k_mnemonic mnemonic)
{
    const unsigned dn = (op >> 9) & 7;
    const unsigned opmode = (op >> 6) & 7;
    const unsigned size = size_field(opmode);

    set_op(d, mnemonic, size);
    if (opmode & 4) {
        add_reg(d, V2_AM_DN, dn, V2_ACC_READ);
        return decode_ea(d, (op >> 3) & 7, op & 7, size, EA_MEM_ALT, V2_ACC_RW);
    }
    if (!decode_ea(d, (op >> 3) & 7, op & 7, size, EA_DATA, V2_ACC_READ)) {
        return false;
    }
    add_reg(d, V2_AM_DN, dn, V2_ACC_RW);
    return true;
}

/* MULU, MULS, DIVU, DIVS (word forms). */
static bool decode_muldiv(decoder *d, unsigned op, v2_m68k_mnemonic mnemonic)
{
    set_op(d, mnemonic, V2_SIZE_W);
    if (!decode_ea(d, (op >> 3) & 7, op & 7, V2_SIZE_W, EA_DATA, V2_ACC_READ)) {
        return false;
    }
    add_reg(d, V2_AM_DN, (op >> 9) & 7, V2_ACC_RW);
    return true;
}

static bool decode_line8(decoder *d, unsigned op)
{
    const unsigned opmode = (op >> 6) & 7;
    const unsigned mode = (op >> 3) & 7;

    if (opmode == 3) {
        return decode_muldiv(d, op, V2_OP_DIVU);
    }
    if (opmode == 7) {
        return decode_muldiv(d, op, V2_OP_DIVS);
    }
    if (opmode == 4 && mode <= 1) {
        return decode_pair(d, op, V2_OP_SBCD, V2_SIZE_B);
    }
    if ((opmode == 5 || opmode == 6) && mode <= 1) {
        return false; /* PACK, UNPK (68020) */
    }
    return decode_logical(d, op, V2_OP_OR);
}

/* ADD/SUB and their A and X forms (lines 1101 and 1001). */
static bool decode_addsub(decoder *d, unsigned op, bool add)
{
    const unsigned dn = (op >> 9) & 7;
    const unsigned opmode = (op >> 6) & 7;
    const unsigned mode = (op >> 3) & 7;
    const unsigned size = size_field(opmode);

    if (opmode == 3 || opmode == 7) {
        const unsigned asize = opmode == 3 ? V2_SIZE_W : V2_SIZE_L;

        set_op(d, add ? V2_OP_ADDA : V2_OP_SUBA, asize);
        if (!decode_ea(d, mode, op & 7, asize, EA_ALL, V2_ACC_READ)) {
            return false;
        }
        add_reg(d, V2_AM_AN, dn, V2_ACC_RW);
        return true;
    }
    if ((opmode & 4) && mode <= 1) {
        return decode_pair(d, op, add ? V2_OP_ADDX : V2_OP_SUBX, size);
    }
    set_op(d, add ? V2_OP_ADD : V2_OP_SUB, size);
    if (opmode & 4) {
        add_reg(d, V2_AM_DN, dn, V2_ACC_READ);
        return decode_ea(d, mode, op & 7, size, EA_MEM_ALT, V2_ACC_RW);
    }
    if (!decode_ea(d, mode, op & 7, size, size == V2_SIZE_B ? EA_ALL & ~EA_AN : EA_ALL,
                   V2_ACC_READ)) {
        return false;
    }
    add_reg(d, V2_AM_DN, dn, V2_ACC_RW);
    return true;
}

static bool decode_lineb(decoder *d, unsigned op)
{
    const unsigned dn = (op >> 9) & 7;
    const unsigned opmode = (op >> 6) & 7;
    const unsigned mode = (op >> 3) & 7;
    const unsigned size = size_field(opmode);

    if (opmode == 3 || opmode == 7) {
        const unsigned asize = opmode == 3 ? V2_SIZE_W : V2_SIZE_L;

        set_op(d, V2_OP_CMPA, asize);
        if (!decode_ea(d, mode, op & 7, asize, EA_ALL, V2_ACC_READ)) {
            return false;
        }
        add_reg(d, V2_AM_AN, dn, V2_ACC_READ);
        return true;
    }
    if (opmode & 4) {
        if (mode == 1) {
            set_op(d, V2_OP_CMPM, size);
            add_reg(d, V2_AM_AN_POST, op & 7, V2_ACC_READ);
            add_reg(d, V2_AM_AN_POST, dn, V2_ACC_READ);
            return true;
        }
        set_op(d, V2_OP_EOR, size);
        add_reg(d, V2_AM_DN, dn, V2_ACC_READ);
        return decode_ea(d, mode, op & 7, size, EA_DATA_ALT, V2_ACC_RW);
    }
    set_op(d, V2_OP_CMP, size);
    if (!decode_ea(d, mode, op & 7, size, size == V2_SIZE_B ? EA_ALL & ~EA_AN : EA_ALL,
                   V2_ACC_READ)) {
        return false;
    }
    add_reg(d, V2_AM_DN, dn, V2_ACC_READ);
    return true;
}

static bool decode_linec(decoder *d, unsigned op)
{
    const unsigned rx = (op >> 9) & 7;
    const unsigned ry = op & 7;
    const unsigned opmode = (op >> 6) & 7;
    const unsigned mode = (op >> 3) & 7;

    if (opmode == 3) {
        return decode_muldiv(d, op, V2_OP_MULU);
    }
    if (opmode == 7) {
        return decode_muldiv(d, op, V2_OP_MULS);
    }
    if (opmode == 4 && mode <= 1) {
        return decode_pair(d, op, V2_OP_ABCD, V2_SIZE_B);
    }
    if (opmode == 5 && mode <= 1) {
        const v2_m68k_mode kind = mode == 0 ? V2_AM_DN : V2_AM_AN;

        set_op(d, V2_OP_EXG, V2_SIZE_L);
        add_reg(d, kind, rx, V2_ACC_RW);
        add_reg(d, kind, ry, V2_ACC_RW);
        return true;
    }
    if (opmode == 6 && mode == 1) {
        set_op(d, V2_OP_EXG, V2_SIZE_L);
        add_reg(d, V2_AM_DN, rx, V2_ACC_RW);
        add_reg(d, V2_AM_AN, ry, V2_ACC_RW);
        return true;
    }
    return decode_logical(d, op, V2_OP_AND);
}

static bool decode_linee(decoder *d, unsigned op)
{
    static const v2_m68k_mnemonic shifts[4][2] = {{V2_OP_ASR, V2_OP_ASL},
                                                  {V2_OP_LSR, V2_OP_LSL},
                                                  {V2_OP_ROXR, V2_OP_ROXL},
                                                  {V2_OP_ROR, V2_OP_ROL}};
    const unsigned left = (op >> 8) & 1;
    const unsigned size = size_field(op >> 6);

    if (size == V2_SIZE_NONE) {
        if (op & 0x0800) {
            return false; /* bit field instructions (68020) */
        }
        set_op(d, shifts[(op >> 9) & 3][left], V2_SIZE_W);
        return decode_ea(d, (op >> 3) & 7, op & 7, V2_SIZE_W, EA_MEM_ALT, V2_ACC_RW);
    }
    {
        const unsigned count = (op >> 9) & 7;

        set_op(d, shifts[(op >> 3) & 3][left], size);
        if (op & 0x20) {
            add_reg(d, V2_AM_DN, count, V2_ACC_READ);
        } else {
            add_immediate(d, count == 0 ? 8u : count);
        }
        add_reg(d, V2_AM_DN, op & 7, V2_ACC_RW);
        return true;
    }
}

/* ---------------------------------------------------------------------------------------------
 * Flow and register usage
 */

static unsigned address_registers_used(const v2_m68k_operand *o)
{
    switch (o->mode) {
    case V2_AM_AN_IND:
    case V2_AM_AN_POST:
    case V2_AM_AN_PRE:
    case V2_AM_AN_DISP:
        return V2_M68K_REG_A(o->reg);
    case V2_AM_AN_INDEX:
        return V2_M68K_REG_A(o->reg) | 1u << o->index;
    case V2_AM_PC_INDEX:
        return 1u << o->index;
    default:
        return 0;
    }
}

static void compute_registers(v2_m68k_insn *insn)
{
    unsigned read = 0;
    unsigned written = 0;

    for (unsigned i = 0; i < insn->operand_count; ++i) {
        const v2_m68k_operand *o = &insn->op[i];

        switch (o->mode) {
        case V2_AM_DN:
        case V2_AM_AN: {
            const unsigned bit =
                o->mode == V2_AM_DN ? V2_M68K_REG_D(o->reg) : V2_M68K_REG_A(o->reg);

            if (o->access & V2_ACC_READ) {
                read |= bit;
            }
            if (o->access & V2_ACC_WRITE) {
                written |= bit;
            }
            break;
        }
        case V2_AM_REGLIST:
            if (o->access & V2_ACC_READ) {
                read |= o->value;
            }
            if (o->access & V2_ACC_WRITE) {
                written |= o->value;
            }
            break;
        default:
            read |= address_registers_used(o);
            if (o->mode == V2_AM_AN_POST || o->mode == V2_AM_AN_PRE) {
                written |= V2_M68K_REG_A(o->reg);
            }
            break;
        }
    }
    switch (insn->mnemonic) {
    case V2_OP_BSR:
    case V2_OP_JSR:
    case V2_OP_RTS:
    case V2_OP_RTR:
    case V2_OP_RTE:
    case V2_OP_PEA:
    case V2_OP_LINK:
    case V2_OP_UNLK:
        read |= V2_M68K_REG_SP;
        written |= V2_M68K_REG_SP;
        break;
    default:
        break;
    }
    insn->regs_read = (uint16_t)read;
    insn->regs_written = (uint16_t)written;
}

static bool is_direct_address(const v2_m68k_operand *o)
{
    return o->mode == V2_AM_ABS_W || o->mode == V2_AM_ABS_L || o->mode == V2_AM_PC_DISP;
}

static void compute_flow(v2_m68k_insn *insn)
{
    switch (insn->mnemonic) {
    case V2_OP_BRA:
        insn->flow = V2_FLOW_JUMP;
        break;
    case V2_OP_BSR:
        insn->flow = V2_FLOW_CALL;
        break;
    case V2_OP_BCC:
    case V2_OP_DBCC:
        insn->flow = V2_FLOW_BRANCH;
        break;
    case V2_OP_JMP:
    case V2_OP_JSR: {
        const bool jump = insn->mnemonic == V2_OP_JMP;

        if (is_direct_address(&insn->op[0])) {
            insn->target = insn->op[0].value & V2_M68K_ADDRESS_MASK;
            insn->has_target = true;
            insn->flow = jump ? V2_FLOW_JUMP : V2_FLOW_CALL;
        } else {
            insn->flow = jump ? V2_FLOW_JUMP_INDIRECT : V2_FLOW_CALL_INDIRECT;
        }
        break;
    }
    case V2_OP_RTS:
    case V2_OP_RTR:
    case V2_OP_RTE:
        insn->flow = V2_FLOW_RETURN;
        break;
    case V2_OP_TRAP:
        insn->flow = V2_FLOW_TRAP;
        break;
    case V2_OP_ILLEGAL:
        insn->flow = V2_FLOW_STOP;
        break;
    case V2_OP_LINEA:
        insn->flow = V2_FLOW_LINE_A;
        break;
    case V2_OP_LINEF:
        insn->flow = V2_FLOW_LINE_F;
        break;
    default:
        insn->flow = V2_FLOW_NEXT;
        break;
    }
}

bool v2_m68k_decode(const uint8_t *code, size_t available, uint32_t pc, v2_m68k_insn *insn)
{
    decoder d;
    unsigned op;
    bool ok;

    memset(insn, 0, sizeof *insn);
    insn->pc = pc;
    insn->length = 2;
    insn->flow = V2_FLOW_INVALID;
    if (available < 2 || (pc & 1u) != 0) {
        if (available >= 2) {
            insn->opcode = v2_read_be16(code);
        }
        return false;
    }
    op = v2_read_be16(code);
    insn->opcode = (uint16_t)op;
    d.code = code;
    d.available = available;
    d.pc = pc;
    d.offset = 2;
    d.insn = insn;

    switch (op >> 12) {
    case 0x0:
        ok = decode_line0(&d, op);
        break;
    case 0x1:
    case 0x2:
    case 0x3:
        ok = decode_move(&d, op);
        break;
    case 0x4:
        ok = decode_line4(&d, op);
        break;
    case 0x5:
        ok = decode_line5(&d, op);
        break;
    case 0x6:
        ok = decode_line6(&d, op);
        break;
    case 0x7:
        ok = decode_line7(&d, op);
        break;
    case 0x8:
        ok = decode_line8(&d, op);
        break;
    case 0x9:
        ok = decode_addsub(&d, op, false);
        break;
    case 0xA:
        ok = set_op(&d, V2_OP_LINEA, V2_SIZE_NONE);
        break;
    case 0xB:
        ok = decode_lineb(&d, op);
        break;
    case 0xC:
        ok = decode_linec(&d, op);
        break;
    case 0xD:
        ok = decode_addsub(&d, op, true);
        break;
    case 0xE:
        ok = decode_linee(&d, op);
        break;
    default:
        ok = set_op(&d, V2_OP_LINEF, V2_SIZE_NONE);
        break;
    }

    if (!ok) {
        memset(insn, 0, sizeof *insn);
        insn->pc = pc;
        insn->opcode = (uint16_t)op;
        insn->length = 2;
        insn->flow = V2_FLOW_INVALID;
        return false;
    }
    insn->length = (uint8_t)d.offset;
    compute_flow(insn);
    compute_registers(insn);
    return true;
}

const char *v2_m68k_condition_name(unsigned cond)
{
    static const char *const names[16] = {"t",  "f",  "hi", "ls", "cc", "cs", "ne", "eq",
                                          "vc", "vs", "pl", "mi", "ge", "lt", "gt", "le"};

    return names[cond & 15];
}
