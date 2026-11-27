/*
 * Motorola-syntax text of decoded 68000 instructions.
 *
 * The text is meant to be accepted by common 68000 assemblers (vasm's Motorola
 * syntax in particular) and to encode back to the same bytes: sizes are always
 * explicit where the encoding has a choice (branch displacements, absolute
 * address widths, MOVEA, ADDA, ADDI...), and PC-relative operands are written
 * as their target address, as Motorola syntax expects.
 *
 * Numbers below 10 are written in decimal, others in hexadecimal with a '$'.
 */
#include "m68k/m68k.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef struct text {
    char *out;
    size_t capacity;
    size_t length; /* length the text would have, even when truncated */
} text;

static void put(text *t, const char *s)
{
    for (; *s != '\0'; ++s) {
        if (t->length + 1 < t->capacity) {
            t->out[t->length] = *s;
        }
        ++t->length;
    }
    if (t->capacity > 0) {
        t->out[t->length < t->capacity ? t->length : t->capacity - 1] = '\0';
    }
}

static void putf(text *t, const char *format, ...)
{
    char buffer[64];
    va_list args;

    va_start(args, format);
    vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    put(t, buffer);
}

static void put_unsigned(text *t, uint32_t value)
{
    if (value < 10) {
        putf(t, "%u", (unsigned)value);
    } else {
        putf(t, "$%X", (unsigned)value);
    }
}

static void put_signed(text *t, int32_t value)
{
    if (value < 0) {
        put(t, "-");
        put_unsigned(t, (uint32_t)0 - (uint32_t)value);
    } else {
        put_unsigned(t, (uint32_t)value);
    }
}

static const char *const k_names[V2_OP_COUNT] = {
    [V2_OP_INVALID] = "dc.w", [V2_OP_ORI] = "ori",         [V2_OP_ANDI] = "andi",
    [V2_OP_SUBI] = "subi",    [V2_OP_ADDI] = "addi",       [V2_OP_EORI] = "eori",
    [V2_OP_CMPI] = "cmpi",    [V2_OP_BTST] = "btst",       [V2_OP_BCHG] = "bchg",
    [V2_OP_BCLR] = "bclr",    [V2_OP_BSET] = "bset",       [V2_OP_MOVEP] = "movep",
    [V2_OP_MOVE] = "move",    [V2_OP_MOVEA] = "movea",     [V2_OP_NEGX] = "negx",
    [V2_OP_CLR] = "clr",      [V2_OP_NEG] = "neg",         [V2_OP_NOT] = "not",
    [V2_OP_NBCD] = "nbcd",    [V2_OP_SWAP] = "swap",       [V2_OP_PEA] = "pea",
    [V2_OP_EXT] = "ext",      [V2_OP_MOVEM] = "movem",     [V2_OP_TST] = "tst",
    [V2_OP_TAS] = "tas",      [V2_OP_ILLEGAL] = "illegal", [V2_OP_TRAP] = "trap",
    [V2_OP_LINK] = "link",    [V2_OP_UNLK] = "unlk",       [V2_OP_RESET] = "reset",
    [V2_OP_NOP] = "nop",      [V2_OP_STOP] = "stop",       [V2_OP_RTE] = "rte",
    [V2_OP_RTS] = "rts",      [V2_OP_TRAPV] = "trapv",     [V2_OP_RTR] = "rtr",
    [V2_OP_JSR] = "jsr",      [V2_OP_JMP] = "jmp",         [V2_OP_LEA] = "lea",
    [V2_OP_CHK] = "chk",      [V2_OP_ADDQ] = "addq",       [V2_OP_SUBQ] = "subq",
    [V2_OP_SCC] = "s",        [V2_OP_DBCC] = "db",         [V2_OP_BRA] = "bra",
    [V2_OP_BSR] = "bsr",      [V2_OP_BCC] = "b",           [V2_OP_MOVEQ] = "moveq",
    [V2_OP_DIVU] = "divu",    [V2_OP_DIVS] = "divs",       [V2_OP_SBCD] = "sbcd",
    [V2_OP_OR] = "or",        [V2_OP_SUB] = "sub",         [V2_OP_SUBA] = "suba",
    [V2_OP_SUBX] = "subx",    [V2_OP_CMP] = "cmp",         [V2_OP_CMPA] = "cmpa",
    [V2_OP_CMPM] = "cmpm",    [V2_OP_EOR] = "eor",         [V2_OP_MULU] = "mulu",
    [V2_OP_MULS] = "muls",    [V2_OP_ABCD] = "abcd",       [V2_OP_EXG] = "exg",
    [V2_OP_AND] = "and",      [V2_OP_ADD] = "add",         [V2_OP_ADDA] = "adda",
    [V2_OP_ADDX] = "addx",    [V2_OP_ASL] = "asl",         [V2_OP_ASR] = "asr",
    [V2_OP_LSL] = "lsl",      [V2_OP_LSR] = "lsr",         [V2_OP_ROXL] = "roxl",
    [V2_OP_ROXR] = "roxr",    [V2_OP_ROL] = "rol",         [V2_OP_ROR] = "ror",
    [V2_OP_LINEA] = "dc.w",   [V2_OP_LINEF] = "dc.w"};

/* Instructions written without a size suffix: their size is implied. */
static bool has_size_suffix(const v2_m68k_insn *insn)
{
    switch (insn->mnemonic) {
    case V2_OP_INVALID:
    case V2_OP_BTST:
    case V2_OP_BCHG:
    case V2_OP_BCLR:
    case V2_OP_BSET:
    case V2_OP_NBCD:
    case V2_OP_SWAP:
    case V2_OP_PEA:
    case V2_OP_TAS:
    case V2_OP_ILLEGAL:
    case V2_OP_TRAP:
    case V2_OP_LINK:
    case V2_OP_UNLK:
    case V2_OP_RESET:
    case V2_OP_NOP:
    case V2_OP_STOP:
    case V2_OP_RTE:
    case V2_OP_RTS:
    case V2_OP_TRAPV:
    case V2_OP_RTR:
    case V2_OP_JSR:
    case V2_OP_JMP:
    case V2_OP_LEA:
    case V2_OP_SCC:
    case V2_OP_DBCC:
    case V2_OP_MOVEQ:
    case V2_OP_SBCD:
    case V2_OP_ABCD:
    case V2_OP_EXG:
    case V2_OP_LINEA:
    case V2_OP_LINEF:
        return false;
    default:
        return insn->size != V2_SIZE_NONE;
    }
}

static bool is_branch(const v2_m68k_insn *insn)
{
    return insn->mnemonic == V2_OP_BRA || insn->mnemonic == V2_OP_BSR ||
           insn->mnemonic == V2_OP_BCC;
}

size_t v2_m68k_format_mnemonic(const v2_m68k_insn *insn, char *out, size_t capacity)
{
    text t = {out, capacity, 0};
    const unsigned mnemonic = insn->mnemonic < V2_OP_COUNT ? insn->mnemonic : V2_OP_INVALID;

    if (capacity > 0) {
        out[0] = '\0';
    }
    put(&t, k_names[mnemonic]);
    if (mnemonic == V2_OP_SCC || mnemonic == V2_OP_BCC) {
        put(&t, v2_m68k_condition_name(insn->cond));
    } else if (mnemonic == V2_OP_DBCC) {
        put(&t, insn->cond == 1 ? "ra" : v2_m68k_condition_name(insn->cond));
    }
    if (is_branch(insn)) {
        put(&t, insn->size == V2_SIZE_B ? ".s" : ".w");
    } else if (has_size_suffix(insn)) {
        put(&t, insn->size == V2_SIZE_B ? ".b" : (insn->size == V2_SIZE_W ? ".w" : ".l"));
    }
    return t.length;
}

static void put_an(text *t, unsigned reg)
{
    if (reg == 7) {
        put(t, "sp");
    } else {
        putf(t, "a%u", reg);
    }
}

static void put_index(text *t, const v2_m68k_operand *o)
{
    if (o->index < 8) {
        putf(t, "d%u", (unsigned)o->index);
    } else {
        put_an(t, o->index - 8u);
    }
    put(t, o->index_long ? ".l" : ".w");
}

static void put_reglist(text *t, uint32_t mask)
{
    bool first = true;

    for (unsigned bank = 0; bank < 2; ++bank) {
        unsigned i = 0;

        while (i < 8) {
            unsigned j;

            if ((mask & (1u << (bank * 8 + i))) == 0) {
                ++i;
                continue;
            }
            j = i;
            while (j + 1 < 8 && (mask & (1u << (bank * 8 + j + 1))) != 0) {
                ++j;
            }
            if (!first) {
                put(t, "/");
            }
            first = false;
            putf(t, "%c%u", bank == 0 ? 'd' : 'a', i);
            if (j > i) {
                putf(t, "-%c%u", bank == 0 ? 'd' : 'a', j);
            }
            i = j + 1;
        }
    }
    if (first) {
        put(t, "0"); /* empty list: not expressible, flagged non-canonical by the decoder */
    }
}

/* Address-like number: hexadecimal, symbol when available. */
static void put_address(text *t, const v2_m68k_insn *insn, unsigned index, uint32_t value,
                        v2_m68k_symbolizer symbolize, void *context)
{
    char name[128];

    if (symbolize != NULL && symbolize(context, insn, index, value, name, sizeof name)) {
        put(t, name);
        return;
    }
    putf(t, "$%X", (unsigned)value);
}

static uint32_t size_mask(unsigned size)
{
    return size == V2_SIZE_B ? 0xFFu : (size == V2_SIZE_W ? 0xFFFFu : 0xFFFFFFFFu);
}

static void put_immediate(text *t, const v2_m68k_insn *insn, unsigned index,
                          v2_m68k_symbolizer symbolize, void *context)
{
    const v2_m68k_operand *o = &insn->op[index];
    char name[128];

    put(t, "#");
    if (symbolize != NULL && symbolize(context, insn, index, o->value, name, sizeof name)) {
        put(t, name);
        return;
    }
    switch (insn->mnemonic) {
    case V2_OP_MOVEQ:
    case V2_OP_LINK:
        put_signed(t, (int32_t)o->value);
        return;
    case V2_OP_ADDQ:
    case V2_OP_SUBQ:
    case V2_OP_TRAP:
    case V2_OP_BTST:
    case V2_OP_BCHG:
    case V2_OP_BCLR:
    case V2_OP_BSET:
        putf(t, "%u", (unsigned)o->value);
        return;
    case V2_OP_STOP:
        put_unsigned(t, o->value);
        return;
    default:
        break;
    }
    if (insn->mnemonic >= V2_OP_ASL && insn->mnemonic <= V2_OP_ROR) {
        putf(t, "%u", (unsigned)o->value);
        return;
    }
    put_unsigned(t, o->value & size_mask(insn->size));
}

static void put_operand(text *t, const v2_m68k_insn *insn, unsigned index,
                        v2_m68k_symbolizer symbolize, void *context)
{
    const v2_m68k_operand *o = &insn->op[index];

    switch (o->mode) {
    case V2_AM_DN:
        putf(t, "d%u", (unsigned)o->reg);
        break;
    case V2_AM_AN:
        put_an(t, o->reg);
        break;
    case V2_AM_AN_IND:
        put(t, "(");
        put_an(t, o->reg);
        put(t, ")");
        break;
    case V2_AM_AN_POST:
        put(t, "(");
        put_an(t, o->reg);
        put(t, ")+");
        break;
    case V2_AM_AN_PRE:
        put(t, "-(");
        put_an(t, o->reg);
        put(t, ")");
        break;
    case V2_AM_AN_DISP:
        put_signed(t, o->disp);
        put(t, "(");
        put_an(t, o->reg);
        put(t, ")");
        break;
    case V2_AM_AN_INDEX:
        put_signed(t, o->disp);
        put(t, "(");
        put_an(t, o->reg);
        put(t, ",");
        put_index(t, o);
        put(t, ")");
        break;
    case V2_AM_ABS_W:
        put(t, "(");
        put_address(t, insn, index, o->value, symbolize, context);
        put(t, ").w");
        break;
    case V2_AM_ABS_L:
        put(t, "(");
        put_address(t, insn, index, o->value, symbolize, context);
        put(t, ").l");
        break;
    case V2_AM_PC_DISP:
        put_address(t, insn, index, o->value, symbolize, context);
        put(t, "(pc)");
        break;
    case V2_AM_PC_INDEX:
        put_address(t, insn, index, o->value, symbolize, context);
        put(t, "(pc,");
        put_index(t, o);
        put(t, ")");
        break;
    case V2_AM_IMM:
        put_immediate(t, insn, index, symbolize, context);
        break;
    case V2_AM_REGLIST:
        put_reglist(t, o->value);
        break;
    case V2_AM_SR:
        put(t, "sr");
        break;
    case V2_AM_CCR:
        put(t, "ccr");
        break;
    case V2_AM_USP:
        put(t, "usp");
        break;
    case V2_AM_TARGET:
        put_address(t, insn, index, o->value, symbolize, context);
        break;
    default:
        put(t, "?");
        break;
    }
}

size_t v2_m68k_format_operands(const v2_m68k_insn *insn, char *out, size_t capacity,
                               v2_m68k_symbolizer symbolize, void *context)
{
    text t = {out, capacity, 0};

    if (capacity > 0) {
        out[0] = '\0';
    }
    switch (insn->mnemonic) {
    case V2_OP_INVALID:
    case V2_OP_LINEA:
    case V2_OP_LINEF:
        putf(&t, "$%04X", (unsigned)insn->opcode);
        return t.length;
    default:
        break;
    }
    for (unsigned i = 0; i < insn->operand_count; ++i) {
        if (i > 0) {
            put(&t, ",");
        }
        put_operand(&t, insn, i, symbolize, context);
    }
    return t.length;
}

size_t v2_m68k_format(const v2_m68k_insn *insn, char *out, size_t capacity,
                      v2_m68k_symbolizer symbolize, void *context)
{
    char mnemonic[16];
    char operands[192];
    text t = {out, capacity, 0};

    if (capacity > 0) {
        out[0] = '\0';
    }
    v2_m68k_format_mnemonic(insn, mnemonic, sizeof mnemonic);
    v2_m68k_format_operands(insn, operands, sizeof operands, symbolize, context);
    put(&t, mnemonic);
    if (operands[0] != '\0') {
        put(&t, " ");
        put(&t, operands);
    }
    return t.length;
}
