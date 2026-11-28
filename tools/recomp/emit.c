/*
 * C code of one function.
 *
 * Each instruction is written as the interpreter executes it (src/m68k/
 * m68k_cpu.c, execute() and the functions it calls), statement for
 * statement: the same effective address steps, the same order of reads and
 * writes, the same cycle additions between them, the same m68k_alu.h
 * functions for the flags. Only what the decoder knows is folded: the
 * operation, the operand modes and registers, the constants. Any change to
 * the interpreter's semantics must be made here too; the corpus test
 * (tests/test_native.c) compares the two on thousands of instructions.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "m68k/m68k_alu.h"
#include "m68k/m68k_cpu.h"
#include "recomp/recomp.h"

/* Operand kinds once resolved (as the interpreter's K_*). */
enum { OK_NONE, OK_D, OK_A, OK_MEM, OK_IMM, OK_SR, OK_CCR, OK_USP };

typedef struct opnd {
    int kind;
    unsigned reg;
    char ea[8];     /* variable holding the address (OK_MEM) */
    char imm[64];   /* value (OK_IMM) */
} opnd;

typedef struct emitter {
    FILE *out;
    const rc_module *m;
    size_t function;
    const rc_insn *ri;
    const v2_m68k_insn *in;
    uint32_t next;            /* listing address of the next instruction */
    const rc_insn *following; /* the instruction written after this one in the function */
    unsigned indent;          /* nesting level of the lines written */
} emitter;

static void line(emitter *e, const char *format, ...)
{
    va_list args;

    for (unsigned i = 0; i < e->indent; ++i) {
        fputs("    ", e->out);
    }
    va_start(args, format);
    vfprintf(e->out, format, args);
    va_end(args);
    fputc('\n', e->out);
}

/* ---------------------------------------------------------------------------------------------
 * Names and addresses
 */

void rc_function_name(const rc_module *m, size_t function, char *out, size_t capacity)
{
    snprintf(out, capacity, "v2n_%s_%06X", m->name, (unsigned)m->functions[function].entry);
}

void rc_base(const rc_module *m, char *out, size_t capacity)
{
    if (m->relocatable) {
        snprintf(out, capacity, "v2n_base_%s", m->name);
    } else {
        snprintf(out, capacity, "0x%06Xu", (unsigned)m->link_base);
    }
}

void rc_address(const rc_module *m, uint32_t pc, char *out, size_t capacity)
{
    /* Not masked: a PC-relative address is a 32-bit value, which an address error frame shows. */
    if (!m->relocatable) {
        snprintf(out, capacity, "0x%06Xu", (unsigned)pc);
    } else if (pc >= m->link_base) {
        snprintf(out, capacity, "(v2n_base_%s + 0x%Xu)", m->name, (unsigned)(pc - m->link_base));
    } else {
        snprintf(out, capacity, "(v2n_base_%s - 0x%Xu)", m->name, (unsigned)(m->link_base - pc));
    }
}

typedef struct addr_text {
    char s[64];
} addr_text;

static addr_text rt(const emitter *e, uint32_t pc)
{
    addr_text t;

    rc_address(e->m, pc, t.s, sizeof t.s);
    return t;
}

static uint32_t size_mask(unsigned size)
{
    return size == 1 ? 0xFFu : (size == 2 ? 0xFFFFu : 0xFFFFFFFFu);
}

/* A constant from the extension at operand offset ext: a module address when relocated. */
static addr_text constant(const emitter *e, const v2_m68k_operand *o, uint32_t value)
{
    addr_text t;

    if (e->m->relocatable && o->ext != 0 && rc_reloc_at(e->m, e->ri->pc + o->ext) == 4) {
        rc_address(e->m, value, t.s, sizeof t.s);
    } else {
        snprintf(t.s, sizeof t.s, "0x%08Xu", (unsigned)value);
    }
    return t;
}

/* Bytes of extension an operand has in the instruction. */
static unsigned extension_size(const v2_m68k_operand *o, unsigned size)
{
    switch (o->mode) {
    case V2_AM_ABS_L:
        return 4;
    case V2_AM_IMM:
        return size == 4 ? 4u : 2u;
    case V2_AM_REGLIST:
    case V2_AM_AN_DISP:
    case V2_AM_AN_INDEX:
    case V2_AM_ABS_W:
    case V2_AM_PC_DISP:
    case V2_AM_PC_INDEX:
        return 2;
    default:
        return 0;
    }
}

const char *rc_untranslatable(const rc_module *m, const rc_insn *ri)
{
    const v2_m68k_insn *in = &ri->insn;

    /* A volatile range only holds rewritten extension words: operation words stay as they are. */
    for (unsigned i = 0; i < in->operand_count; ++i) {
        const v2_m68k_operand *o = &in->op[i];
        unsigned bytes = extension_size(o, in->size);

        if (o->ext == 0 || bytes == 0) {
            continue;
        }
        /* Bounded by the next extension (a static bit number is a word in a long operation). */
        for (unsigned j = 0; j < in->operand_count; ++j) {
            if (in->op[j].ext > o->ext && in->op[j].ext - o->ext < bytes) {
                bytes = in->op[j].ext - o->ext;
            }
        }
        if (o->ext + bytes > in->length) {
            bytes = in->length - o->ext;
        }
        for (unsigned k = 0; k < bytes; k += 2) {
            if (rc_is_volatile(m, ri->pc + o->ext + k) && o->mode != V2_AM_AN_DISP) {
                return "an extension word other than a displacement is rewritten by the program";
            }
        }
        if (m->relocatable) {
            for (unsigned k = 0; k < bytes; ++k) {
                const unsigned mark = rc_reloc_at(m, ri->pc + o->ext + k);

                if (mark == 2 || (mark == 4 && k != 0)) {
                    return "a relocation the translation does not handle";
                }
            }
            if (rc_reloc_at(m, ri->pc + o->ext) == 4 && o->mode != V2_AM_ABS_L &&
                o->mode != V2_AM_IMM) {
                return "a relocated operand of an unexpected kind";
            }
        }
    }
    return NULL;
}

/* ---------------------------------------------------------------------------------------------
 * Operands
 */

static void index_expr(const v2_m68k_operand *o, char *out, size_t capacity)
{
    char reg[16];

    if (o->index < 8) {
        snprintf(reg, sizeof reg, "c->d[%u]", (unsigned)o->index);
    } else {
        snprintf(reg, sizeof reg, "c->a[%u]", (unsigned)(o->index - 8));
    }
    if (o->index_long) {
        snprintf(out, capacity, "%s", reg);
    } else {
        snprintf(out, capacity, "v2_alu_sext16(%s)", reg);
    }
}

static unsigned step_of(unsigned reg, unsigned size)
{
    return (size == 1 && reg == 7) ? 2u : size;
}

/* resolve(): the effective address of operand index, as the interpreter computes it. */
static void resolve(emitter *e, unsigned index, unsigned size, opnd *p)
{
    const v2_m68k_operand *o = &e->in->op[index];
    char ix[32];

    memset(p, 0, sizeof *p);
    p->reg = o->reg;
    snprintf(p->ea, sizeof p->ea, "ea%u", index);
    switch (o->mode) {
    case V2_AM_DN:
        p->kind = OK_D;
        break;
    case V2_AM_AN:
        p->kind = OK_A;
        break;
    case V2_AM_AN_IND:
        p->kind = OK_MEM;
        line(e, "uint32_t %s = c->a[%u];", p->ea, o->reg);
        break;
    case V2_AM_AN_POST:
        p->kind = OK_MEM;
        line(e, "uint32_t %s = c->a[%u];", p->ea, o->reg);
        line(e, "c->a[%u] += %uu;", o->reg, step_of(o->reg, size));
        break;
    case V2_AM_AN_PRE:
        p->kind = OK_MEM;
        line(e, "c->a[%u] -= %uu;", o->reg, step_of(o->reg, size));
        line(e, "uint32_t %s = c->a[%u];", p->ea, o->reg);
        line(e, "c->cycles += 2;");
        break;
    case V2_AM_AN_DISP:
        p->kind = OK_MEM;
        if (rc_is_volatile(e->m, e->ri->pc + o->ext)) {
            line(e, "uint32_t %s = c->a[%u] + v2_alu_sext16(v2n_code16(c, %s));", p->ea, o->reg,
                 rt(e, e->ri->pc + o->ext).s);
        } else {
            line(e, "uint32_t %s = c->a[%u] + 0x%08Xu;", p->ea, o->reg, (unsigned)o->disp);
        }
        break;
    case V2_AM_AN_INDEX:
        p->kind = OK_MEM;
        index_expr(o, ix, sizeof ix);
        line(e, "uint32_t %s = c->a[%u] + 0x%08Xu + %s;", p->ea, o->reg, (unsigned)o->disp, ix);
        line(e, "c->cycles += 2;");
        break;
    case V2_AM_ABS_W:
        p->kind = OK_MEM;
        line(e, "uint32_t %s = 0x%08Xu;", p->ea, (unsigned)o->value);
        break;
    case V2_AM_ABS_L:
        p->kind = OK_MEM;
        line(e, "uint32_t %s = %s;", p->ea, constant(e, o, o->value).s);
        break;
    case V2_AM_PC_DISP:
        p->kind = OK_MEM;
        line(e, "uint32_t %s = %s;", p->ea, rt(e, o->value).s);
        break;
    case V2_AM_PC_INDEX:
        p->kind = OK_MEM;
        index_expr(o, ix, sizeof ix);
        line(e, "uint32_t %s = %s + %s;", p->ea, rt(e, o->value).s, ix);
        line(e, "c->cycles += 2;");
        break;
    case V2_AM_IMM:
        p->kind = OK_IMM;
        snprintf(p->imm, sizeof p->imm, "%s", constant(e, o, o->value).s);
        break;
    case V2_AM_SR:
        p->kind = OK_SR;
        break;
    case V2_AM_CCR:
        p->kind = OK_CCR;
        break;
    case V2_AM_USP:
        p->kind = OK_USP;
        break;
    default:
        p->kind = OK_NONE;
        break;
    }
}

/* ea_read() into a new variable. */
static void read_into(emitter *e, const opnd *p, unsigned size, const char *var)
{
    const uint32_t mask = size_mask(size);

    switch (p->kind) {
    case OK_D:
        if (size == 4) {
            line(e, "uint32_t %s = c->d[%u];", var, p->reg);
        } else {
            line(e, "uint32_t %s = c->d[%u] & 0x%Xu;", var, p->reg, mask);
        }
        break;
    case OK_A:
        if (size == 4) {
            line(e, "uint32_t %s = c->a[%u];", var, p->reg);
        } else {
            line(e, "uint32_t %s = c->a[%u] & 0x%Xu;", var, p->reg, mask);
        }
        break;
    case OK_MEM:
        line(e, "uint32_t %s = v2n_rd%u(c, %s);", var, size * 8u, p->ea);
        break;
    case OK_IMM:
        line(e, "uint32_t %s = (uint32_t)(%s) & 0x%Xu;", var, p->imm, mask);
        break;
    case OK_SR:
        line(e, "uint32_t %s = c->sr;", var);
        break;
    case OK_CCR:
        line(e, "uint32_t %s = c->sr & 0xFFu;", var);
        break;
    case OK_USP:
        line(e, "uint32_t %s = c->usp;", var);
        break;
    default:
        line(e, "uint32_t %s = 0;", var);
        break;
    }
}

/* ea_write(). */
static void write_from(emitter *e, const opnd *p, unsigned size, const char *value)
{
    const uint32_t mask = size_mask(size);

    switch (p->kind) {
    case OK_D:
        if (size == 4) {
            line(e, "c->d[%u] = %s;", p->reg, value);
        } else {
            line(e, "c->d[%u] = (c->d[%u] & 0x%08Xu) | ((%s) & 0x%Xu);", p->reg, p->reg,
                 (unsigned)~mask, value, mask);
        }
        break;
    case OK_A:
        line(e, "c->a[%u] = %s;", p->reg, value);
        break;
    case OK_MEM:
        line(e, "v2n_wr%u(c, %s, %s);", size * 8u, p->ea, value);
        break;
    case OK_SR:
        line(e, "v2_m68k_set_sr(c, (uint16_t)(%s));", value);
        break;
    case OK_CCR:
        line(e, "c->sr = (uint16_t)((c->sr & 0xFF00u) | ((%s) & 0x1Fu));", value);
        break;
    case OK_USP:
        line(e, "c->usp = %s;", value);
        break;
    default:
        break;
    }
}

static bool reg_or_imm(const opnd *p)
{
    return p->kind == OK_D || p->kind == OK_A || p->kind == OK_IMM;
}

/* ---------------------------------------------------------------------------------------------
 * Control flow
 */

/* Index of the function whose entry is the listing address pc, or RC_NO_FUNCTION. */
static uint32_t function_entered_at(const rc_module *m, uint32_t pc)
{
    const rc_insn *ri = rc_insn_at(m, pc);

    if (ri == NULL || ri->function == RC_NO_FUNCTION || m->functions[ri->function].entry != pc) {
        return RC_NO_FUNCTION;
    }
    return ri->function;
}

/*
 * Goes on at target, the stop check already made and c->pc not necessarily
 * set. At the end of the instruction's block (and only there), the next
 * instruction written is reached by falling through.
 */
static void transfer(emitter *e, uint32_t target)
{
    const rc_insn *ri = rc_insn_at(e->m, target);
    uint32_t f;

    if (ri != NULL && ri->function == e->function) {
        if (ri != e->following || e->indent != 2) {
            line(e, "goto L_%06X;", (unsigned)target);
        }
        return;
    }
    f = function_entered_at(e->m, target);
    line(e, "c->pc = %s;", rt(e, target).s);
    if (f != RC_NO_FUNCTION) {
        char name[48];

        rc_function_name(e->m, f, name, sizeof name);
        line(e, "V2N_JUMP(%s);", name);
    } else {
        line(e, "return;");
    }
}

/* Stop check, then on to target. */
static void go_on(emitter *e, uint32_t target)
{
    line(e, "if (V2N_STOP(c)) {");
    line(e, "    c->pc = %s;", rt(e, target).s);
    line(e, "    return;");
    line(e, "}");
    transfer(e, target);
}

/* After an instruction that changed SR or anything the run loop must see first. */
static void leave(emitter *e, uint32_t target)
{
    line(e, "c->pc = %s;", rt(e, target).s);
    line(e, "return;");
}

/* A call whose target address is in c->pc and whose return address is the next instruction. */
static void call(emitter *e, bool known, uint32_t target)
{
    const uint32_t f = known ? function_entered_at(e->m, target) : RC_NO_FUNCTION;

    line(e, "if (V2N_STOP(c)) {");
    line(e, "    return;");
    line(e, "}");
    if (f != RC_NO_FUNCTION) {
        char name[48];

        rc_function_name(e->m, f, name, sizeof name);
        line(e, "%s(c);", name);
    } else {
        line(e, "{");
        line(e, "    v2_native_fn f = v2_native_find(c, c->pc);");
        line(e, "    if (f == NULL) {");
        line(e, "        return;");
        line(e, "    }");
        line(e, "    f(c);");
        line(e, "}");
    }
    line(e, "if (c->pc != %s || V2N_STOP(c)) {", rt(e, e->next).s);
    line(e, "    return;");
    line(e, "}");
    transfer(e, e->next);
}

/* An indirect jump: the target in c->pc. */
static void jump_indirect(emitter *e)
{
    line(e, "if (V2N_STOP(c)) {");
    line(e, "    return;");
    line(e, "}");
    line(e, "{");
    line(e, "    v2_native_fn f = v2_native_find(c, c->pc);");
    line(e, "    if (f == NULL) {");
    line(e, "        return;");
    line(e, "    }");
    line(e, "    V2N_JUMP(f);");
    line(e, "}");
}

/* ---------------------------------------------------------------------------------------------
 * Instruction groups (the interpreter's functions of the same names)
 */

static void emit_move(emitter *e)
{
    const unsigned size = e->in->size;
    opnd s;
    opnd d;

    resolve(e, 0, size, &s);
    read_into(e, &s, size, "v");
    resolve(e, 1, size, &d);
    if (e->in->op[1].mode == V2_AM_AN_PRE) {
        line(e, "c->cycles -= 2;");
    }
    write_from(e, &d, size, "v");
    if (s.kind == OK_SR || s.kind == OK_USP || d.kind == OK_SR || d.kind == OK_CCR ||
        d.kind == OK_USP) {
        if (d.kind == OK_SR || d.kind == OK_CCR) {
            line(e, "c->cycles += 8;");
        } else if (s.kind == OK_SR) {
            line(e, "c->cycles += %u;", d.kind == OK_D ? 2u : 4u);
        }
        return;
    }
    line(e, "v2_alu_logic(c, %u, v);", size);
}

static void emit_binary(emitter *e, unsigned op)
{
    const unsigned size = e->in->size;
    opnd s;
    opnd d;

    resolve(e, 0, size, &s);
    read_into(e, &s, size, "sv");
    resolve(e, 1, size, &d);
    if (d.kind == OK_A) {
        line(e, "c->a[%u] %s= sv;", d.reg, op == V2_OP_ADD ? "+" : "-");
        line(e, "c->cycles += 4;");
        return;
    }
    if (d.kind == OK_CCR || d.kind == OK_SR) {
        const char *sym = op == V2_OP_AND ? "&" : (op == V2_OP_OR ? "|" : "^");

        line(e, "uint32_t dv = %s;", d.kind == OK_CCR ? "c->sr & 0xFFu" : "c->sr");
        line(e, "uint32_t r = dv %s sv;", sym);
        write_from(e, &d, size, "r");
        line(e, "c->cycles += 12;");
        return;
    }
    read_into(e, &d, size, "dv");
    switch (op) {
    case V2_OP_ADD:
        line(e, "uint32_t r = v2_alu_add(c, %u, sv, dv, 0, false);", size);
        break;
    case V2_OP_SUB:
        line(e, "uint32_t r = v2_alu_sub(c, %u, sv, dv, 0, false, false);", size);
        break;
    case V2_OP_AND:
        line(e, "uint32_t r = dv & sv;");
        line(e, "v2_alu_logic(c, %u, r);", size);
        break;
    case V2_OP_OR:
        line(e, "uint32_t r = dv | sv;");
        line(e, "v2_alu_logic(c, %u, r);", size);
        break;
    default:
        line(e, "uint32_t r = dv ^ sv;");
        line(e, "v2_alu_logic(c, %u, r);", size);
        break;
    }
    write_from(e, &d, size, "r");
    if (size == 4 && d.kind == OK_D) {
        line(e, "c->cycles += %u;", reg_or_imm(&s) ? 4u : 2u);
    }
}

static void emit_adda(emitter *e)
{
    const unsigned size = e->in->size;
    opnd s;

    resolve(e, 0, size, &s);
    read_into(e, &s, size, "v");
    if (size == 2) {
        line(e, "v = v2_alu_sext16(v);");
    }
    line(e, "c->a[%u] %s= v;", e->in->op[1].reg, e->in->mnemonic == V2_OP_ADDA ? "+" : "-");
    line(e, "c->cycles += %u;", (size == 2 || reg_or_imm(&s)) ? 4u : 2u);
}

static void emit_extended(emitter *e)
{
    const unsigned size = e->in->size;
    const unsigned mn = e->in->mnemonic;
    opnd s;
    opnd d;

    resolve(e, 0, size, &s);
    read_into(e, &s, size, "sv");
    resolve(e, 1, size, &d);
    read_into(e, &d, size, "dv");
    switch (mn) {
    case V2_OP_ADDX:
        line(e, "uint32_t r = v2_alu_add(c, %u, sv, dv, v2_alu_x(c), true);", size);
        break;
    case V2_OP_SUBX:
        line(e, "uint32_t r = v2_alu_sub(c, %u, sv, dv, v2_alu_x(c), true, false);", size);
        break;
    case V2_OP_ABCD:
        line(e, "uint32_t r = v2_alu_abcd(c, sv, dv);");
        break;
    default:
        line(e, "uint32_t r = v2_alu_sbcd(c, sv, dv);");
        break;
    }
    write_from(e, &d, size, "r");
    if (d.kind == OK_D) {
        if (mn == V2_OP_ABCD || mn == V2_OP_SBCD) {
            line(e, "c->cycles += 2;");
        } else if (size == 4) {
            line(e, "c->cycles += 4;");
        }
    } else {
        line(e, "c->cycles -= 2;");
    }
}

static void emit_compare(emitter *e)
{
    const unsigned size = e->in->size;
    opnd s;
    opnd d;

    resolve(e, 0, size, &s);
    read_into(e, &s, size, "sv");
    resolve(e, 1, size, &d);
    if (e->in->mnemonic == V2_OP_CMPA) {
        if (size == 2) {
            line(e, "sv = v2_alu_sext16(sv);");
        }
        line(e, "v2_alu_sub(c, 4, sv, c->a[%u], 0, false, true);", d.reg);
        line(e, "c->cycles += 2;");
        return;
    }
    read_into(e, &d, size, "dv");
    line(e, "v2_alu_sub(c, %u, sv, dv, 0, false, true);", size);
    if (size == 4 && d.kind == OK_D) {
        line(e, "c->cycles += 2;");
    }
}

static void emit_unary(emitter *e)
{
    const unsigned size = e->in->size;
    const unsigned mn = e->in->mnemonic;
    opnd d;

    resolve(e, 0, size, &d);
    if (mn == V2_OP_CLR) {
        write_from(e, &d, size, "0u");
        line(e, "c->sr = (uint16_t)((c->sr & ~(V2_SR_N | V2_SR_V | V2_SR_C)) | V2_SR_Z);");
        if (d.kind == OK_D) {
            if (size == 4) {
                line(e, "c->cycles += 2;");
            }
        } else {
            line(e, "c->cycles += %u;", size == 4 ? 8u : 4u);
        }
        return;
    }
    if (mn == V2_OP_TST) {
        read_into(e, &d, size, "v");
        line(e, "v2_alu_logic(c, %u, v);", size);
        return;
    }
    read_into(e, &d, size, "v");
    switch (mn) {
    case V2_OP_NOT:
        line(e, "uint32_t r = ~v;");
        line(e, "v2_alu_logic(c, %u, r);", size);
        break;
    case V2_OP_NEG:
        line(e, "uint32_t r = v2_alu_sub(c, %u, v, 0, 0, false, false);", size);
        break;
    case V2_OP_NEGX:
        line(e, "uint32_t r = v2_alu_sub(c, %u, v, 0, v2_alu_x(c), true, false);", size);
        break;
    case V2_OP_NBCD:
        line(e, "uint32_t r = v2_alu_nbcd(c, v);");
        break;
    default: /* TAS */
        line(e, "v2_alu_logic(c, 1, v);");
        line(e, "uint32_t r = v | 0x80u;");
        break;
    }
    write_from(e, &d, size, "r");
    if (d.kind == OK_D) {
        if (size == 4 || mn == V2_OP_NBCD) {
            line(e, "c->cycles += 2;");
        }
    } else if (mn == V2_OP_TAS) {
        line(e, "c->cycles += 2;");
    }
}

static void emit_muldiv(emitter *e)
{
    const unsigned mn = e->in->mnemonic;
    const unsigned reg = e->in->op[1].reg;
    opnd s;

    if (mn != V2_OP_MULS) {
        line(e, "uint16_t sr = (uint16_t)(c->sr & ~(V2_SR_N | V2_SR_Z | V2_SR_V | V2_SR_C));");
    }
    resolve(e, 0, 2, &s);
    read_into(e, &s, 2, "sv");
    switch (mn) {
    case V2_OP_MULU:
        line(e, "uint32_t r = (c->d[%u] & 0xFFFFu) * sv;", reg);
        line(e, "c->d[%u] = r;", reg);
        line(e, "c->sr = sr;");
        line(e, "v2_alu_logic(c, 4, r);");
        line(e, "c->cycles += v2_alu_mul_cycles(false, (uint16_t)sv) - 4u;");
        return;
    case V2_OP_MULS:
        line(e, "uint32_t r = (uint32_t)((int32_t)(int16_t)(uint16_t)c->d[%u] * "
                "(int32_t)(int16_t)(uint16_t)sv);",
             reg);
        line(e, "c->d[%u] = r;", reg);
        line(e, "v2_alu_logic(c, 4, r);");
        line(e, "c->cycles += v2_alu_mul_cycles(true, (uint16_t)sv) - 4u;");
        return;
    case V2_OP_DIVU:
        line(e, "uint32_t dividend = c->d[%u];", reg);
        line(e, "if (sv == 0) {");
        line(e, "    c->sr = sr;");
        line(e, "    v2_m68k_exception_timed(c, V2_VEC_ZERO_DIVIDE, %s, 14);", rt(e, e->next).s);
        line(e, "    return;");
        line(e, "}");
        line(e, "uint32_t quotient = dividend / sv;");
        line(e, "c->cycles += v2_alu_divu_cycles(dividend, (uint16_t)sv) - 4u;");
        line(e, "if (quotient > 0xFFFFu) {");
        line(e, "    c->sr = (uint16_t)(sr | V2_SR_V | V2_SR_N);");
        line(e, "} else {");
        line(e, "    c->d[%u] = (dividend %% sv) << 16 | quotient;", reg);
        line(e, "    if (quotient == 0) {");
        line(e, "        sr |= V2_SR_Z;");
        line(e, "    }");
        line(e, "    if (quotient & 0x8000u) {");
        line(e, "        sr |= V2_SR_N;");
        line(e, "    }");
        line(e, "    c->sr = sr;");
        line(e, "}");
        return;
    default: /* DIVS */
        line(e, "int32_t dividend = (int32_t)c->d[%u];", reg);
        line(e, "int32_t divisor = (int16_t)(uint16_t)sv;");
        line(e, "if (divisor == 0) {");
        line(e, "    c->sr = sr;");
        line(e, "    v2_m68k_exception_timed(c, V2_VEC_ZERO_DIVIDE, %s, 14);", rt(e, e->next).s);
        line(e, "    return;");
        line(e, "}");
        line(e, "c->cycles += v2_alu_divs_cycles(dividend, (int16_t)divisor) - 4u;");
        line(e, "if (dividend == INT32_MIN && divisor == -1) {");
        line(e, "    c->sr = (uint16_t)(sr | V2_SR_V | V2_SR_N);");
        line(e, "} else {");
        line(e, "    int32_t quotient = dividend / divisor;");
        line(e, "    int32_t remainder = dividend %% divisor;");
        line(e, "    if (quotient < -32768 || quotient > 32767) {");
        line(e, "        c->sr = (uint16_t)(sr | V2_SR_V | V2_SR_N);");
        line(e, "    } else {");
        line(e, "        c->d[%u] = ((uint32_t)remainder & 0xFFFFu) << 16 | ((uint32_t)quotient & "
                "0xFFFFu);",
             reg);
        line(e, "        if (quotient == 0) {");
        line(e, "            sr |= V2_SR_Z;");
        line(e, "        }");
        line(e, "        if (quotient < 0) {");
        line(e, "            sr |= V2_SR_N;");
        line(e, "        }");
        line(e, "        c->sr = sr;");
        line(e, "    }");
        line(e, "}");
        return;
    }
}

static void emit_shift(emitter *e)
{
    const unsigned mn = e->in->mnemonic;

    if (e->in->operand_count == 1) {
        opnd d;

        resolve(e, 0, 2, &d);
        read_into(e, &d, 2, "v");
        line(e, "uint32_t r = v2_alu_shift(c, %u, 2, v, 1);", mn);
        write_from(e, &d, 2, "r");
        return;
    }
    {
        const unsigned size = e->in->size;
        const unsigned reg = e->in->op[1].reg;
        const uint32_t mask = size_mask(size);

        if (e->in->op[0].mode == V2_AM_IMM) {
            line(e, "const unsigned count = %uu;", (unsigned)e->in->op[0].value);
        } else {
            line(e, "const unsigned count = c->d[%u] & 63u;", e->in->op[0].reg);
        }
        line(e, "uint32_t r = v2_alu_shift(c, %u, %u, c->d[%u], count);", mn, size, reg);
        if (size == 4) {
            line(e, "c->d[%u] = r;", reg);
        } else {
            line(e, "c->d[%u] = (c->d[%u] & 0x%08Xu) | (r & 0x%Xu);", reg, reg, (unsigned)~mask,
                 mask);
        }
        line(e, "c->cycles += 2u + 2u * count%s;", size == 4 ? " + 2u" : "");
    }
}

static void emit_bit(emitter *e)
{
    const unsigned mn = e->in->mnemonic;
    opnd d;

    if (e->in->op[0].mode == V2_AM_IMM) {
        line(e, "uint32_t bit = %uu;", (unsigned)e->in->op[0].value);
    } else {
        line(e, "uint32_t bit = c->d[%u];", e->in->op[0].reg);
    }
    resolve(e, 1, e->in->size, &d);
    if (d.kind == OK_D) {
        line(e, "bit &= 31u;");
        line(e, "uint32_t v = c->d[%u];", d.reg);
    } else {
        line(e, "bit &= 7u;");
        read_into(e, &d, 1, "v");
    }
    line(e, "const uint32_t mask = 1u << bit;");
    line(e, "if (v & mask) {");
    line(e, "    c->sr &= (uint16_t)~V2_SR_Z;");
    line(e, "} else {");
    line(e, "    c->sr |= V2_SR_Z;");
    line(e, "}");
    if (mn == V2_OP_BTST) {
        if (d.kind == OK_D) {
            line(e, "c->cycles += 2;");
        }
        return;
    }
    if (mn == V2_OP_BCHG) {
        line(e, "v ^= mask;");
    } else if (mn == V2_OP_BCLR) {
        line(e, "v &= ~mask;");
    } else {
        line(e, "v |= mask;");
    }
    if (d.kind == OK_D) {
        line(e, "c->d[%u] = v;", d.reg);
        line(e, "c->cycles += %uu + (bit >= 16 ? 2u : 0u);", mn == V2_OP_BCLR ? 4u : 2u);
    } else {
        write_from(e, &d, 1, "v");
    }
}

static void reg_name(unsigned i, char *out, size_t capacity)
{
    snprintf(out, capacity, i < 8 ? "c->d[%u]" : "c->a[%u]", i < 8 ? i : i - 8);
}

static void emit_movem(emitter *e)
{
    const unsigned size = e->in->size;
    char reg[16];

    if (e->in->op[0].mode == V2_AM_REGLIST) {
        const uint32_t list = e->in->op[0].value;
        const v2_m68k_operand *mo = &e->in->op[1];

        if (mo->mode == V2_AM_AN_PRE) {
            line(e, "uint32_t address = c->a[%u];", mo->reg);
            for (int i = 15; i >= 0; --i) {
                if (list & (1u << i)) {
                    reg_name((unsigned)i, reg, sizeof reg);
                    line(e, "address -= %u;", size);
                    line(e, "v2n_wr%u(c, address, %s);", size * 8u, reg);
                }
            }
            line(e, "c->a[%u] = address;", mo->reg);
        } else {
            opnd p;

            resolve(e, 1, size, &p);
            line(e, "uint32_t address = %s;", p.ea);
            for (unsigned i = 0; i < 16; ++i) {
                if (list & (1u << i)) {
                    reg_name(i, reg, sizeof reg);
                    line(e, "v2n_wr%u(c, address, %s);", size * 8u, reg);
                    line(e, "address += %u;", size);
                }
            }
        }
        return;
    }
    {
        const uint32_t list = e->in->op[1].value;
        const v2_m68k_operand *mo = &e->in->op[0];

        line(e, "c->cycles += 4;");
        if (mo->mode == V2_AM_AN_POST) {
            line(e, "uint32_t address = c->a[%u];", mo->reg);
        } else {
            opnd p;

            resolve(e, 0, size, &p);
            line(e, "uint32_t address = %s;", p.ea);
        }
        for (unsigned i = 0; i < 16; ++i) {
            if (list & (1u << i)) {
                reg_name(i, reg, sizeof reg);
                if (size == 2) {
                    line(e, "%s = v2_alu_sext16(v2n_rd16(c, address));", reg);
                } else {
                    line(e, "%s = v2n_rd32(c, address);", reg);
                }
                line(e, "address += %u;", size);
            }
        }
        if (mo->mode == V2_AM_AN_POST) {
            line(e, "c->a[%u] = address;", mo->reg);
        }
    }
}

static void emit_movep(emitter *e)
{
    const v2_m68k_insn *in = e->in;

    if (in->op[0].mode == V2_AM_DN) {
        line(e, "const uint32_t v = c->d[%u];", in->op[0].reg);
        line(e, "const uint32_t address = c->a[%u] + 0x%08Xu;", in->op[1].reg,
             (unsigned)in->op[1].disp);
        if (in->size == 4) {
            line(e, "v2n_wr8(c, address, v >> 24);");
            line(e, "v2n_wr8(c, address + 2, v >> 16);");
            line(e, "v2n_wr8(c, address + 4, v >> 8);");
            line(e, "v2n_wr8(c, address + 6, v);");
        } else {
            line(e, "v2n_wr8(c, address, v >> 8);");
            line(e, "v2n_wr8(c, address + 2, v);");
        }
        return;
    }
    line(e, "const uint32_t address = c->a[%u] + 0x%08Xu;", in->op[0].reg,
         (unsigned)in->op[0].disp);
    if (in->size == 4) {
        line(e, "uint32_t v = v2n_rd8(c, address) << 24;");
        line(e, "v |= v2n_rd8(c, address + 2) << 16;");
        line(e, "v |= v2n_rd8(c, address + 4) << 8;");
        line(e, "v |= v2n_rd8(c, address + 6);");
        line(e, "c->d[%u] = v;", in->op[1].reg);
    } else {
        line(e, "uint32_t v = v2n_rd8(c, address) << 8;");
        line(e, "v |= v2n_rd8(c, address + 2);");
        line(e, "c->d[%u] = (c->d[%u] & 0xFFFF0000u) | v;", in->op[1].reg, in->op[1].reg);
    }
}

static bool indexed(const v2_m68k_operand *o)
{
    return o->mode == V2_AM_AN_INDEX || o->mode == V2_AM_PC_INDEX;
}

static void exception_at(emitter *e, const char *vector, uint32_t stacked)
{
    line(e, "v2_m68k_exception(c, %s, %s);", vector, rt(e, stacked).s);
    line(e, "return;");
}

/*
 * The body of the instruction and what follows it. The instruction's own
 * cycles (two per byte) are already counted.
 */
static void emit_body(emitter *e)
{
    const v2_m68k_insn *in = e->in;
    const unsigned size = in->size;
    opnd p;

    switch (in->mnemonic) {
    case V2_OP_MOVE:
        emit_move(e);
        if (in->op[1].mode == V2_AM_SR) {
            leave(e, e->next); /* the interrupt mask may have changed */
            return;
        }
        break;
    case V2_OP_MOVEA:
        resolve(e, 0, size, &p);
        read_into(e, &p, size, "v");
        line(e, "c->a[%u] = %s;", in->op[1].reg, size == 2 ? "v2_alu_sext16(v)" : "v");
        break;
    case V2_OP_MOVEQ:
        line(e, "c->d[%u] = 0x%08Xu;", in->op[1].reg, (unsigned)in->op[0].value);
        line(e, "v2_alu_logic(c, 4, 0x%08Xu);", (unsigned)in->op[0].value);
        break;
    case V2_OP_MOVEM:
        emit_movem(e);
        break;
    case V2_OP_MOVEP:
        emit_movep(e);
        break;
    case V2_OP_ADD:
    case V2_OP_ADDI:
    case V2_OP_ADDQ:
        emit_binary(e, V2_OP_ADD);
        break;
    case V2_OP_SUB:
    case V2_OP_SUBI:
    case V2_OP_SUBQ:
        emit_binary(e, V2_OP_SUB);
        break;
    case V2_OP_AND:
    case V2_OP_ANDI:
    case V2_OP_OR:
    case V2_OP_ORI:
    case V2_OP_EOR:
    case V2_OP_EORI: {
        const unsigned op = (in->mnemonic == V2_OP_AND || in->mnemonic == V2_OP_ANDI)
                                ? V2_OP_AND
                                : ((in->mnemonic == V2_OP_OR || in->mnemonic == V2_OP_ORI)
                                       ? V2_OP_OR
                                       : V2_OP_EOR);

        emit_binary(e, op);
        if (in->op[1].mode == V2_AM_SR) {
            leave(e, e->next);
            return;
        }
        break;
    }
    case V2_OP_ADDA:
    case V2_OP_SUBA:
        emit_adda(e);
        break;
    case V2_OP_ADDX:
    case V2_OP_SUBX:
    case V2_OP_ABCD:
    case V2_OP_SBCD:
        emit_extended(e);
        break;
    case V2_OP_CMP:
    case V2_OP_CMPA:
    case V2_OP_CMPI:
    case V2_OP_CMPM:
        emit_compare(e);
        break;
    case V2_OP_CLR:
    case V2_OP_TST:
    case V2_OP_NOT:
    case V2_OP_NEG:
    case V2_OP_NEGX:
    case V2_OP_NBCD:
    case V2_OP_TAS:
        emit_unary(e);
        break;
    case V2_OP_MULU:
    case V2_OP_MULS:
    case V2_OP_DIVU:
    case V2_OP_DIVS:
        emit_muldiv(e);
        break;
    case V2_OP_ASL:
    case V2_OP_ASR:
    case V2_OP_LSL:
    case V2_OP_LSR:
    case V2_OP_ROXL:
    case V2_OP_ROXR:
    case V2_OP_ROL:
    case V2_OP_ROR:
        emit_shift(e);
        break;
    case V2_OP_BTST:
    case V2_OP_BCHG:
    case V2_OP_BCLR:
    case V2_OP_BSET:
        emit_bit(e);
        break;
    case V2_OP_EXT:
        if (size == 2) {
            line(e, "c->d[%u] = (c->d[%u] & 0xFFFF0000u) | (v2_alu_sext8(c->d[%u]) & 0xFFFFu);",
                 in->op[0].reg, in->op[0].reg, in->op[0].reg);
            line(e, "v2_alu_logic(c, 2, c->d[%u]);", in->op[0].reg);
        } else {
            line(e, "c->d[%u] = v2_alu_sext16(c->d[%u]);", in->op[0].reg, in->op[0].reg);
            line(e, "v2_alu_logic(c, 4, c->d[%u]);", in->op[0].reg);
        }
        break;
    case V2_OP_SWAP:
        line(e, "c->d[%u] = c->d[%u] >> 16 | c->d[%u] << 16;", in->op[0].reg, in->op[0].reg,
             in->op[0].reg);
        line(e, "v2_alu_logic(c, 4, c->d[%u]);", in->op[0].reg);
        break;
    case V2_OP_EXG: {
        char x[16];
        char y[16];

        snprintf(x, sizeof x, in->op[0].mode == V2_AM_DN ? "c->d[%u]" : "c->a[%u]",
                 in->op[0].reg);
        snprintf(y, sizeof y, in->op[1].mode == V2_AM_DN ? "c->d[%u]" : "c->a[%u]",
                 in->op[1].reg);
        line(e, "const uint32_t t = %s;", x);
        line(e, "%s = %s;", x, y);
        line(e, "%s = t;", y);
        line(e, "c->cycles += 2;");
        break;
    }
    case V2_OP_LEA:
        resolve(e, 0, 4, &p);
        line(e, "c->a[%u] = %s;", in->op[1].reg, p.ea);
        if (indexed(&in->op[0])) {
            line(e, "c->cycles += 2;");
        }
        break;
    case V2_OP_PEA:
        resolve(e, 0, 4, &p);
        line(e, "v2n_push32(c, %s);", p.ea);
        if (indexed(&in->op[0])) {
            line(e, "c->cycles += 2;");
        }
        break;
    case V2_OP_JMP:
        resolve(e, 0, 4, &p);
        line(e, "c->pc = %s;", p.ea);
        line(e, "c->cycles += %u;", v2_alu_jump_extra(in->op[0].mode));
        if (in->flow == V2_FLOW_JUMP && in->has_target) {
            go_on(e, in->target);
        } else {
            jump_indirect(e);
        }
        return;
    case V2_OP_JSR:
        resolve(e, 0, 4, &p);
        line(e, "v2n_push32(c, %s);", rt(e, e->next).s);
        line(e, "c->pc = %s;", p.ea);
        line(e, "c->cycles += %u;", v2_alu_jump_extra(in->op[0].mode));
        call(e, in->flow == V2_FLOW_CALL && in->has_target, in->target);
        return;
    case V2_OP_BRA:
        line(e, "c->cycles += %u;", in->length == 2 ? 6u : 2u);
        go_on(e, in->target);
        return;
    case V2_OP_BSR:
        line(e, "v2n_push32(c, %s);", rt(e, e->next).s);
        line(e, "c->pc = %s;", rt(e, in->target).s);
        line(e, "c->cycles += %u;", in->length == 2 ? 6u : 2u);
        call(e, true, in->target);
        return;
    case V2_OP_BCC:
        line(e, "if (v2_alu_condition(c->sr, %u)) {", in->cond);
        ++e->indent;
        line(e, "c->cycles += %u;", in->length == 2 ? 6u : 2u);
        go_on(e, in->target);
        --e->indent;
        line(e, "}");
        line(e, "c->cycles += 4;");
        go_on(e, e->next);
        return;
    case V2_OP_DBCC:
        line(e, "if (!v2_alu_condition(c->sr, %u)) {", in->cond);
        ++e->indent;
        line(e, "const uint32_t count = (c->d[%u] - 1u) & 0xFFFFu;", in->op[0].reg);
        line(e, "c->d[%u] = (c->d[%u] & 0xFFFF0000u) | count;", in->op[0].reg, in->op[0].reg);
        line(e, "if (count != 0xFFFFu) {");
        ++e->indent;
        line(e, "c->cycles += 2;");
        go_on(e, in->target);
        --e->indent;
        line(e, "}");
        line(e, "c->cycles += 6;");
        --e->indent;
        line(e, "} else {");
        line(e, "    c->cycles += 4;");
        line(e, "}");
        go_on(e, e->next);
        return;
    case V2_OP_SCC:
        line(e, "const bool set = v2_alu_condition(c->sr, %u);", in->cond);
        resolve(e, 0, 1, &p);
        write_from(e, &p, 1, "set ? 0xFFu : 0u");
        if (p.kind == OK_D) {
            line(e, "c->cycles += set ? 2u : 0u;");
        } else {
            line(e, "c->cycles += 4;");
        }
        break;
    case V2_OP_RTS:
        line(e, "c->pc = v2n_pop32(c);");
        line(e, "c->cycles += 4;");
        line(e, "return;");
        return;
    case V2_OP_RTR:
        line(e, "const uint32_t ccr = v2n_pop16(c);");
        line(e, "c->pc = v2n_pop32(c);");
        line(e, "c->sr = (uint16_t)((c->sr & 0xFF00u) | (ccr & 0x1Fu));");
        line(e, "c->cycles += 4;");
        line(e, "return;");
        return;
    case V2_OP_RTE:
        line(e, "v2_m68k_return_from_exception(c);");
        line(e, "c->cycles += 4;");
        line(e, "return;");
        return;
    case V2_OP_LINK:
        line(e, "const uint32_t old = c->a[%u];", in->op[0].reg);
        line(e, "c->a[7] -= 4;");
        line(e, "v2n_wr32(c, c->a[7], old);");
        line(e, "c->a[%u] = c->a[7];", in->op[0].reg);
        line(e, "c->a[7] += 0x%08Xu;", (unsigned)in->op[1].value);
        break;
    case V2_OP_UNLK:
        if (in->op[0].reg == 7) {
            line(e, "c->a[7] = v2n_rd32(c, c->a[7]);");
        } else {
            line(e, "c->a[7] = c->a[%u];", in->op[0].reg);
            line(e, "c->a[%u] = v2n_rd32(c, c->a[7]);", in->op[0].reg);
            line(e, "c->a[7] += 4;");
        }
        break;
    case V2_OP_TRAP: {
        char vector[32];

        snprintf(vector, sizeof vector, "V2_VEC_TRAP + %u", (unsigned)(in->op[0].value & 15u));
        exception_at(e, vector, e->next);
        return;
    }
    case V2_OP_TRAPV:
        line(e, "if (c->sr & V2_SR_V) {");
        line(e, "    v2_m68k_exception(c, V2_VEC_TRAPV, %s);", rt(e, e->next).s);
        line(e, "    return;");
        line(e, "}");
        break;
    case V2_OP_CHK:
        resolve(e, 0, 2, &p);
        read_into(e, &p, 2, "b");
        line(e, "const int32_t bound = (int16_t)(uint16_t)b;");
        line(e, "const int32_t value = (int16_t)(uint16_t)c->d[%u];", in->op[1].reg);
        line(e, "c->cycles += 6;");
        line(e, "if (value < 0) {");
        line(e, "    c->sr |= V2_SR_N;");
        line(e, "    v2_m68k_exception(c, V2_VEC_CHK, %s);", rt(e, e->next).s);
        line(e, "    return;");
        line(e, "}");
        line(e, "if (value > bound) {");
        line(e, "    c->sr &= (uint16_t)~V2_SR_N;");
        line(e, "    v2_m68k_exception(c, V2_VEC_CHK, %s);", rt(e, e->next).s);
        line(e, "    return;");
        line(e, "}");
        break;
    case V2_OP_NOP:
        break;
    case V2_OP_STOP:
        line(e, "v2_m68k_set_sr(c, (uint16_t)0x%04Xu);", (unsigned)(in->op[0].value & 0xFFFFu));
        line(e, "c->stopped = true;");
        leave(e, e->next);
        return;
    case V2_OP_RESET:
        line(e, "if (c->bus.reset != NULL) {");
        line(e, "    c->bus.reset(c->bus.context);");
        line(e, "}");
        line(e, "c->cycles += 128;");
        break;
    case V2_OP_ILLEGAL:
        exception_at(e, "V2_VEC_ILLEGAL", e->ri->pc);
        return;
    case V2_OP_LINEA:
        exception_at(e, "V2_VEC_LINE_A", e->ri->pc);
        return;
    case V2_OP_LINEF:
        exception_at(e, "V2_VEC_LINE_F", e->ri->pc);
        return;
    default:
        exception_at(e, "V2_VEC_ILLEGAL", e->ri->pc);
        return;
    }
    go_on(e, e->next);
}

static void emit_instruction(emitter *e)
{
    const rc_insn *ri = e->ri;
    char text[128];
    addr_text pc = rt(e, ri->pc);

    v2_m68k_format(&ri->insn, text, sizeof text, NULL, NULL);
    for (char *t = text; *t != '\0'; ++t) {
        if (t[0] == '*' && t[1] == '/') {
            t[0] = '?';
        }
    }
    fprintf(e->out, "L_%06X: /* %s */\n", (unsigned)ri->pc, text);
    e->indent = 1;
    if (ri->watch) {
        line(e, "if (V2N_WATCH(c, %s)) {", pc.s);
        line(e, "    return;");
        line(e, "}");
    }
    if (ri->pc == e->m->functions[e->function].entry) {
        /* The routine's entry: a version rewritten in C may be checked against this code. */
        char self[48];

        rc_function_name(e->m, e->function, self, sizeof self);
        line(e, "if (V2N_UNLIKELY(v2n_rewrites_%s[%zu] != NULL) &&", e->m->name, e->function);
        line(e, "    v2_native_rewrite_hook(c, v2n_rewrites_%s[%zu], %s, %s)) {", e->m->name,
             e->function, self, pc.s);
        line(e, "    return;");
        line(e, "}");
    }
    line(e, "c->last_pc = %s;", pc.s);
    line(e, "++c->native_instructions;");
    if (ri->insn.privileged) {
        line(e, "V2N_PRIVILEGED(c, %s);", pc.s);
    }
    line(e, "c->cycles += %u;", (unsigned)ri->insn.length * 2u);
    line(e, "{");
    e->indent = 2;
    emit_body(e);
    e->indent = 1;
    line(e, "}");
}

void rc_emit_function(FILE *out, const rc_module *m, size_t function)
{
    const rc_function *f = &m->functions[function];
    emitter e;
    char name[48];

    memset(&e, 0, sizeof e);
    e.out = out;
    e.m = m;
    e.function = function;
    rc_function_name(m, function, name, sizeof name);
    fprintf(out, "\nvoid %s(v2_m68k_cpu *c)\n{\n", name);
    fprintf(out, "    if (c->pc == %s) {\n        goto L_%06X;\n    }\n",
            rt(&e, f->entry).s, (unsigned)f->entry);
    fprintf(out, "    switch ((c->pc - %s) >> 1) {\n", rt(&e, f->low).s);
    for (size_t i = 0; i < f->count; ++i) {
        const rc_insn *ri = &m->insns[f->members[i]];

        fprintf(out, "    case 0x%Xu:\n        goto L_%06X;\n", (unsigned)((ri->pc - f->low) >> 1),
                (unsigned)ri->pc);
    }
    fprintf(out, "    default:\n        return;\n    }\n");
    for (size_t i = 0; i < f->count; ++i) {
        e.ri = &m->insns[f->members[i]];
        e.in = &e.ri->insn;
        e.next = e.ri->pc + e.in->length;
        e.following = i + 1 < f->count ? &m->insns[f->members[i + 1]] : NULL;
        emit_instruction(&e);
    }
    fprintf(out, "}\n");
}
