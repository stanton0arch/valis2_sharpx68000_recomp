/*
 * Motorola 68000 instruction decoder and Motorola-syntax formatter.
 *
 * The decoder covers the instruction set of the original 68000; encodings
 * that only later processors define (68010 MOVEC, 68020 long branches, bit
 * fields, scaled or full index words...) are reported as invalid.
 *
 * A decoded instruction gives its mnemonic, operation size, operands with
 * their addressing modes and how each one is accessed, the encoded length,
 * its effect on the control flow and the registers it reads and writes.
 *
 * Some encodings carry bits that the 68000 ignores (the upper byte of a byte
 * immediate, bits 8-10 of an index extension word, the upper byte of a static
 * bit number). They decode normally but are flagged as non-canonical, since an
 * assembler would not reproduce them from assembler text.
 *
 * Addresses are 32-bit values as the CPU computes them; the address bus only
 * uses the low 24 bits (see V2_M68K_ADDRESS_MASK). Branch and jump targets are
 * already masked.
 */
#ifndef V2_M68K_M68K_H
#define V2_M68K_M68K_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define V2_M68K_ADDRESS_MASK UINT32_C(0x00FFFFFF)

enum { V2_M68K_MAX_LENGTH = 10 }; /* longest 68000 instruction, in bytes */

typedef enum v2_m68k_mnemonic {
    V2_OP_INVALID = 0,
    V2_OP_ORI,
    V2_OP_ANDI,
    V2_OP_SUBI,
    V2_OP_ADDI,
    V2_OP_EORI,
    V2_OP_CMPI,
    V2_OP_BTST,
    V2_OP_BCHG,
    V2_OP_BCLR,
    V2_OP_BSET,
    V2_OP_MOVEP,
    V2_OP_MOVE,
    V2_OP_MOVEA,
    V2_OP_NEGX,
    V2_OP_CLR,
    V2_OP_NEG,
    V2_OP_NOT,
    V2_OP_NBCD,
    V2_OP_SWAP,
    V2_OP_PEA,
    V2_OP_EXT,
    V2_OP_MOVEM,
    V2_OP_TST,
    V2_OP_TAS,
    V2_OP_ILLEGAL,
    V2_OP_TRAP,
    V2_OP_LINK,
    V2_OP_UNLK,
    V2_OP_RESET,
    V2_OP_NOP,
    V2_OP_STOP,
    V2_OP_RTE,
    V2_OP_RTS,
    V2_OP_TRAPV,
    V2_OP_RTR,
    V2_OP_JSR,
    V2_OP_JMP,
    V2_OP_LEA,
    V2_OP_CHK,
    V2_OP_ADDQ,
    V2_OP_SUBQ,
    V2_OP_SCC,
    V2_OP_DBCC,
    V2_OP_BRA,
    V2_OP_BSR,
    V2_OP_BCC,
    V2_OP_MOVEQ,
    V2_OP_DIVU,
    V2_OP_DIVS,
    V2_OP_SBCD,
    V2_OP_OR,
    V2_OP_SUB,
    V2_OP_SUBA,
    V2_OP_SUBX,
    V2_OP_CMP,
    V2_OP_CMPA,
    V2_OP_CMPM,
    V2_OP_EOR,
    V2_OP_MULU,
    V2_OP_MULS,
    V2_OP_ABCD,
    V2_OP_EXG,
    V2_OP_AND,
    V2_OP_ADD,
    V2_OP_ADDA,
    V2_OP_ADDX,
    V2_OP_ASL,
    V2_OP_ASR,
    V2_OP_LSL,
    V2_OP_LSR,
    V2_OP_ROXL,
    V2_OP_ROXR,
    V2_OP_ROL,
    V2_OP_ROR,
    V2_OP_LINEA, /* unimplemented opcode $Axxx (line 1010 exception) */
    V2_OP_LINEF, /* unimplemented opcode $Fxxx (line 1111 exception; Human68k DOS calls) */
    V2_OP_COUNT
} v2_m68k_mnemonic;

/* Operation sizes, as byte counts. Branches use B for the short form. */
typedef enum v2_m68k_size {
    V2_SIZE_NONE = 0,
    V2_SIZE_B = 1,
    V2_SIZE_W = 2,
    V2_SIZE_L = 4
} v2_m68k_size;

typedef enum v2_m68k_mode {
    V2_AM_NONE = 0,
    V2_AM_DN,       /* Dn */
    V2_AM_AN,       /* An */
    V2_AM_AN_IND,   /* (An) */
    V2_AM_AN_POST,  /* (An)+ */
    V2_AM_AN_PRE,   /* -(An) */
    V2_AM_AN_DISP,  /* d16(An) */
    V2_AM_AN_INDEX, /* d8(An,Xn) */
    V2_AM_ABS_W,    /* (xxx).w, value sign-extended */
    V2_AM_ABS_L,    /* (xxx).l */
    V2_AM_PC_DISP,  /* d16(PC), value = effective address */
    V2_AM_PC_INDEX, /* d8(PC,Xn), value = effective address without the index */
    V2_AM_IMM,      /* #imm, also the counts embedded in ADDQ, SUBQ, MOVEQ, shifts, TRAP */
    V2_AM_REGLIST,  /* MOVEM register list, bit 0 = D0 ... bit 7 = D7, bit 8 = A0 ... bit 15 = A7 */
    V2_AM_SR,
    V2_AM_CCR,
    V2_AM_USP,
    V2_AM_TARGET /* branch target address */
} v2_m68k_mode;

/* How an instruction uses an operand. Address-only operands (LEA, PEA, JMP, JSR) use none. */
enum { V2_ACC_NONE = 0, V2_ACC_READ = 1, V2_ACC_WRITE = 2, V2_ACC_RW = 3 };

typedef enum v2_m68k_flow {
    V2_FLOW_NEXT = 0,      /* continues with the next instruction */
    V2_FLOW_JUMP,          /* always goes to target */
    V2_FLOW_BRANCH,        /* goes to target or continues (Bcc, DBcc) */
    V2_FLOW_CALL,          /* calls target, then continues (BSR, JSR to a known address) */
    V2_FLOW_JUMP_INDIRECT, /* JMP through a register or an indexed address */
    V2_FLOW_CALL_INDIRECT, /* JSR through a register or an indexed address */
    V2_FLOW_RETURN,        /* RTS, RTR, RTE */
    V2_FLOW_TRAP,          /* TRAP #n: exception handler, then usually the next instruction */
    V2_FLOW_LINE_A,        /* $Axxx opcode */
    V2_FLOW_LINE_F,        /* $Fxxx opcode (Human68k DOS call for $FFxx) */
    V2_FLOW_STOP,          /* ILLEGAL: always raises an exception */
    V2_FLOW_INVALID        /* not a 68000 instruction */
} v2_m68k_flow;

/* Register bit sets: bit n = Dn (n < 8), bit 8 + n = An. */
#define V2_M68K_REG_D(n) (1u << (n))
#define V2_M68K_REG_A(n) (1u << (8 + (n)))
#define V2_M68K_REG_SP V2_M68K_REG_A(7)

typedef struct v2_m68k_operand {
    uint8_t mode;       /* v2_m68k_mode */
    uint8_t reg;        /* register number of Dn, An and the address register modes */
    uint8_t index;      /* index register: 0-7 = D0-D7, 8-15 = A0-A7 */
    uint8_t index_long; /* 1 when the index register is used as a long */
    uint8_t access;     /* V2_ACC_* */
    uint8_t ext;        /* offset of the operand's first extension word in the instruction,
                           0 when the operand is encoded in the operation word alone */
    int32_t disp;       /* displacement of the DISP and INDEX modes */
    uint32_t value;     /* immediate, absolute or effective address, target, register list */
} v2_m68k_operand;

typedef struct v2_m68k_insn {
    uint32_t pc;
    uint16_t opcode;
    uint8_t length;        /* bytes; 2 for an invalid instruction */
    uint8_t mnemonic;      /* v2_m68k_mnemonic */
    uint8_t size;          /* v2_m68k_size */
    uint8_t cond;          /* condition of Bcc, DBcc and Scc (0 = T ... 15 = LE) */
    uint8_t flow;          /* v2_m68k_flow */
    uint8_t operand_count; /* 0 to 2; op[0] is the source, op[1] the destination */
    bool privileged;       /* supervisor-only instruction */
    bool noncanonical;     /* bits ignored by the 68000 are set (see above) */
    bool has_target;
    uint32_t target; /* flow target when has_target */
    uint16_t regs_read;
    uint16_t regs_written;
    v2_m68k_operand op[2];
} v2_m68k_insn;

/*
 * Decodes the instruction at pc, whose bytes start at code. Returns false when
 * the bytes do not hold a valid 68000 instruction (also when it would extend
 * past available): insn is then V2_OP_INVALID, V2_FLOW_INVALID, length 2.
 */
bool v2_m68k_decode(const uint8_t *code, size_t available, uint32_t pc, v2_m68k_insn *insn);

const char *v2_m68k_condition_name(unsigned cond);

/*
 * Optional symbol lookup for the formatter. It is called for branch targets,
 * PC-relative and absolute addresses and immediates, with the operand index
 * and its value; it writes a name and returns true to replace the number.
 */
typedef bool (*v2_m68k_symbolizer)(void *context, const v2_m68k_insn *insn, unsigned operand,
                                   uint32_t value, char *out, size_t capacity);

/* Mnemonic with its size suffix ("move.w", "bne.s", "dbra"). Returns the text length. */
size_t v2_m68k_format_mnemonic(const v2_m68k_insn *insn, char *out, size_t capacity);
/* Operands in Motorola syntax ("#$10,($E80028).l"). Returns the text length. */
size_t v2_m68k_format_operands(const v2_m68k_insn *insn, char *out, size_t capacity,
                               v2_m68k_symbolizer symbolize, void *context);
/* Mnemonic, one space, operands. Returns the text length. */
size_t v2_m68k_format(const v2_m68k_insn *insn, char *out, size_t capacity,
                      v2_m68k_symbolizer symbolize, void *context);

#endif
