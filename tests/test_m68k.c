/*
 * Tests of src/m68k: 68000 decoding and Motorola-syntax formatting.
 *
 * The expected encodings were worked out by hand from the opcode tables of
 * the M68000 Programmer's Reference Manual.
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "m68k/m68k.h"
#include "test.h"

typedef struct decode_case {
    uint32_t pc;
    const char *hex; /* instruction bytes, hexadecimal words */
    const char *text;
    v2_m68k_flow flow;
} decode_case;

static const decode_case k_cases[] = {
    {0x1000, "4E75", "rts", V2_FLOW_RETURN},
    {0x1000, "4E71", "nop", V2_FLOW_NEXT},
    {0x1000, "7001", "moveq #1,d0", V2_FLOW_NEXT},
    {0x1000, "70FF", "moveq #-1,d0", V2_FLOW_NEXT},
    {0x1000, "7E80", "moveq #-$80,d7", V2_FLOW_NEXT},
    {0x1000, "4E4F", "trap #15", V2_FLOW_TRAP},
    {0x1000, "41F900E80000", "lea ($E80000).l,a0", V2_FLOW_NEXT},
    {0x1000, "33FC000100E80028", "move.w #1,($E80028).l", V2_FLOW_NEXT},
    {0x1000, "61000010", "bsr.w $1012", V2_FLOW_CALL},
    {0x1000, "6602", "bne.s $1004", V2_FLOW_BRANCH},
    {0x1000, "6000FFFE", "bra.w $1000", V2_FLOW_JUMP},
    {0x1000, "60FE", "bra.s $1000", V2_FLOW_JUMP},
    {0x1000, "51C8FFFE", "dbra d0,$1000", V2_FLOW_BRANCH},
    {0x1000, "57C9FFFE", "dbeq d1,$1000", V2_FLOW_BRANCH},
    {0x1000, "48E7FFFE", "movem.l d0-d7/a0-a6,-(sp)", V2_FLOW_NEXT},
    {0x1000, "4CDF7FFF", "movem.l (sp)+,d0-d7/a0-a6", V2_FLOW_NEXT},
    {0x1000, "48E7C0C0", "movem.l d0-d1/a0-a1,-(sp)", V2_FLOW_NEXT},
    {0x1000, "4C9F0303", "movem.w (sp)+,d0-d1/a0-a1", V2_FLOW_NEXT},
    {0x1000, "48D00081", "movem.l d0/d7,(a0)", V2_FLOW_NEXT},
    {0x1000, "4E56FFF0", "link a6,#-$10", V2_FLOW_NEXT},
    {0x1000, "4E5E", "unlk a6", V2_FLOW_NEXT},
    {0x1000, "207C00E82000", "movea.l #$E82000,a0", V2_FLOW_NEXT},
    {0x1000, "30280010", "move.w $10(a0),d0", V2_FLOW_NEXT},
    {0x1000, "3028FFFE", "move.w -2(a0),d0", V2_FLOW_NEXT},
    {0x1000, "4A3900E88001", "tst.b ($E88001).l", V2_FLOW_NEXT},
    {0x1000, "0839000400E88001", "btst #4,($E88001).l", V2_FLOW_NEXT},
    {0x1000, "0100", "btst d0,d0", V2_FLOW_NEXT},
    {0x1000, "01D0", "bset d0,(a0)", V2_FLOW_NEXT},
    {0x1000, "08800007", "bclr #7,d0", V2_FLOW_NEXT},
    {0x1000, "01880002", "movep.w d0,2(a0)", V2_FLOW_NEXT},
    {0x1000, "03480004", "movep.l 4(a0),d1", V2_FLOW_NEXT},
    {0x1000, "4EB900080000", "jsr ($80000).l", V2_FLOW_CALL},
    {0x1000, "4EF800C0", "jmp ($C0).w", V2_FLOW_JUMP},
    {0x1000, "4ED0", "jmp (a0)", V2_FLOW_JUMP_INDIRECT},
    {0x1000, "4E90", "jsr (a0)", V2_FLOW_CALL_INDIRECT},
    {0x1000, "4EFB0002", "jmp $1004(pc,d0.w)", V2_FLOW_JUMP_INDIRECT},
    {0x1000, "4EBAFFFE", "jsr $1000(pc)", V2_FLOW_CALL},
    {0x1000, "303B0006", "move.w $1008(pc,d0.w),d0", V2_FLOW_NEXT},
    {0x1000, "D080", "add.l d0,d0", V2_FLOW_NEXT},
    {0x1000, "D0FC0010", "adda.w #$10,a0", V2_FLOW_NEXT},
    {0x1000, "5248", "addq.w #1,a0", V2_FLOW_NEXT},
    {0x1000, "5D8F", "subq.l #6,sp", V2_FLOW_NEXT},
    {0x1000, "508F", "addq.l #8,sp", V2_FLOW_NEXT},
    {0x1000, "E548", "lsl.w #2,d0", V2_FLOW_NEXT},
    {0x1000, "E2A1", "asr.l d1,d1", V2_FLOW_NEXT},
    {0x1000, "E018", "ror.b #8,d0", V2_FLOW_NEXT},
    {0x1000, "E1D0", "asl.w (a0)", V2_FLOW_NEXT},
    {0x1000, "E3D0", "lsl.w (a0)", V2_FLOW_NEXT},
    {0x1000, "E4F81234", "roxr.w ($1234).w", V2_FLOW_NEXT},
    {0x1000, "C340", "exg d1,d0", V2_FLOW_NEXT},
    {0x1000, "C188", "exg d0,a0", V2_FLOW_NEXT},
    {0x1000, "C34F", "exg a1,sp", V2_FLOW_NEXT},
    {0x1000, "B0BC00001000", "cmp.l #$1000,d0", V2_FLOW_NEXT},
    {0x1000, "0C400010", "cmpi.w #$10,d0", V2_FLOW_NEXT},
    {0x1000, "B2FC0010", "cmpa.w #$10,a1", V2_FLOW_NEXT},
    {0x1000, "46FC2700", "move.w #$2700,sr", V2_FLOW_NEXT},
    {0x1000, "40E7", "move.w sr,-(sp)", V2_FLOW_NEXT},
    {0x1000, "44FC0000", "move.w #0,ccr", V2_FLOW_NEXT},
    {0x1000, "007C0700", "ori.w #$700,sr", V2_FLOW_NEXT},
    {0x1000, "023C00FE", "andi.b #$FE,ccr", V2_FLOW_NEXT},
    {0x1000, "0A3C0004", "eori.b #4,ccr", V2_FLOW_NEXT},
    {0x1000, "4E722000", "stop #$2000", V2_FLOW_NEXT},
    {0x1000, "4E73", "rte", V2_FLOW_RETURN},
    {0x1000, "4E77", "rtr", V2_FLOW_RETURN},
    {0x1000, "4AFC", "illegal", V2_FLOW_STOP},
    {0x1000, "FF09", "dc.w $FF09", V2_FLOW_LINE_F},
    {0x1000, "A000", "dc.w $A000", V2_FLOW_LINE_A},
    {0x1000, "C1C1", "muls.w d1,d0", V2_FLOW_NEXT},
    {0x1000, "C0C1", "mulu.w d1,d0", V2_FLOW_NEXT},
    {0x1000, "80C1", "divu.w d1,d0", V2_FLOW_NEXT},
    {0x1000, "81FC0003", "divs.w #3,d0", V2_FLOW_NEXT},
    {0x1000, "8101", "sbcd d1,d0", V2_FLOW_NEXT},
    {0x1000, "C109", "abcd -(a1),-(a0)", V2_FLOW_NEXT},
    {0x1000, "D388", "addx.l -(a0),-(a1)", V2_FLOW_NEXT},
    {0x1000, "9581", "subx.l d1,d2", V2_FLOW_NEXT},
    {0x1000, "B308", "cmpm.b (a0)+,(a1)+", V2_FLOW_NEXT},
    {0x1000, "B141", "eor.w d0,d1", V2_FLOW_NEXT},
    {0x1000, "57C0", "seq d0", V2_FLOW_NEXT},
    {0x1000, "50D0", "st (a0)", V2_FLOW_NEXT},
    {0x1000, "4840", "swap d0", V2_FLOW_NEXT},
    {0x1000, "4880", "ext.w d0", V2_FLOW_NEXT},
    {0x1000, "48C0", "ext.l d0", V2_FLOW_NEXT},
    {0x1000, "487A0010", "pea $1012(pc)", V2_FLOW_NEXT},
    {0x1000, "4878000A", "pea ($A).w", V2_FLOW_NEXT},
    {0x1000, "4E68", "move.l usp,a0", V2_FLOW_NEXT},
    {0x1000, "4E61", "move.l a1,usp", V2_FLOW_NEXT},
    {0x1000, "13FC004100001000", "move.b #$41,($1000).l", V2_FLOW_NEXT},
    {0x1000, "11C01234", "move.b d0,($1234).w", V2_FLOW_NEXT},
    {0x1000, "31C08000", "move.w d0,($FFFF8000).w", V2_FLOW_NEXT},
    {0x1000, "3080", "move.w d0,(a0)", V2_FLOW_NEXT},
    {0x1000, "20C1", "move.l d1,(a0)+", V2_FLOW_NEXT},
    {0x1000, "2101", "move.l d1,-(a0)", V2_FLOW_NEXT},
    {0x1000, "2F00", "move.l d0,-(sp)", V2_FLOW_NEXT},
    {0x1000, "10301004", "move.b 4(a0,d1.w),d0", V2_FLOW_NEXT},
    {0x1000, "10309804", "move.b 4(a0,a1.l),d0", V2_FLOW_NEXT},
    {0x1000, "30700800", "movea.w 0(a0,d0.l),a0", V2_FLOW_NEXT},
    {0x1000, "06400100", "addi.w #$100,d0", V2_FLOW_NEXT},
    {0x1000, "0480FFFFFFFF", "subi.l #$FFFFFFFF,d0", V2_FLOW_NEXT},
    {0x1000, "4280", "clr.l d0", V2_FLOW_NEXT},
    {0x1000, "4250", "clr.w (a0)", V2_FLOW_NEXT},
    {0x1000, "4A40", "tst.w d0", V2_FLOW_NEXT},
    {0x1000, "4AC0", "tas d0", V2_FLOW_NEXT},
    {0x1000, "4800", "nbcd d0", V2_FLOW_NEXT},
    {0x1000, "4180", "chk.w d0,d0", V2_FLOW_NEXT},
    {0x1000, "4440", "neg.w d0", V2_FLOW_NEXT},
    {0x1000, "4680", "not.l d0", V2_FLOW_NEXT},
    {0x1000, "4000", "negx.b d0", V2_FLOW_NEXT},
    {0x1000, "C0BC0000FFFF", "and.l #$FFFF,d0", V2_FLOW_NEXT},
    {0x1000, "827900001000", "or.w ($1000).l,d1", V2_FLOW_NEXT},
    {0x1000, "8350", "or.w d1,(a0)", V2_FLOW_NEXT},
    {0x1000, "9DCE", "suba.l a6,a6", V2_FLOW_NEXT},
    {0x1000, "9240", "sub.w d0,d1", V2_FLOW_NEXT},
    {0x1000, "D248", "add.w a0,d1", V2_FLOW_NEXT},
    {0x1000, "4E76", "trapv", V2_FLOW_NEXT},
    {0x1000, "4E70", "reset", V2_FLOW_NEXT},
    {0x2000, "61FE", "bsr.s $2000", V2_FLOW_CALL},
    {0x1000, "6E000100", "bgt.w $1102", V2_FLOW_BRANCH},
    {0x1000, "640A", "bcc.s $100C", V2_FLOW_BRANCH},
    {0x1000, "21FC000800000118", "move.l #$80000,($118).w", V2_FLOW_NEXT},
};

/* Encodings the 68000 does not define, or that later processors added. */
static const char *const k_invalid[] = {
    "60FF00000000", /* bra.l (68020) */
    "4E7A0801",     /* movec (68010) */
    "0E500000",     /* moves (68010) */
    "49C0",         /* extb.l (68020) */
    "4848",         /* bkpt (68010) */
    "4A48",         /* tst.w a0 (68020) */
    "4E74",         /* rtd (68010) */
    "4C000000",     /* mull (68020) */
    "42C0",         /* move from ccr (68010) */
    "6101",         /* bsr.s to an odd address */
    "7101",         /* moveq with bit 8 set */
    "1048",         /* move.b a0,d0 */
    "1240",         /* movea.b */
    "00FC0000",     /* chk2/cmp2 (68020) */
    "00BC00000000", /* ori.l to ccr */
    "063C0001",     /* addi to ccr */
    "4EFC",         /* jmp #imm */
    "4ED8",         /* jmp (a0)+ */
    "41C0",         /* lea d0,a0 */
    "4C980001",     /* movem.l: register list, then (a0)+ is fine... */
    "E8C0",         /* bit field (68020) */
    "51FC",         /* trapf (68020) */
    "4EB9",         /* truncated */
    "0C7A00000000", /* cmpi.w #0,d16(pc) (68020) */
    "8140",         /* pack (68020) */
};

static unsigned hex_value(char c)
{
    if (c >= '0' && c <= '9') {
        return (unsigned)(c - '0');
    }
    if (c >= 'A' && c <= 'F') {
        return (unsigned)(c - 'A' + 10);
    }
    return (unsigned)(c - 'a' + 10);
}

static size_t parse_hex(const char *hex, uint8_t *out, size_t capacity)
{
    size_t n = 0;

    for (; hex[0] != '\0' && hex[1] != '\0' && n < capacity; hex += 2) {
        out[n++] = (uint8_t)(hex_value(hex[0]) << 4 | hex_value(hex[1]));
    }
    return n;
}

static void test_cases(void)
{
    for (size_t i = 0; i < sizeof k_cases / sizeof k_cases[0]; ++i) {
        const decode_case *c = &k_cases[i];
        uint8_t bytes[16];
        const size_t size = parse_hex(c->hex, bytes, sizeof bytes);
        v2_m68k_insn insn;
        char text[128];
        const bool ok = v2_m68k_decode(bytes, size, c->pc, &insn);

        v2_m68k_format(&insn, text, sizeof text, NULL, NULL);
        CHECK(ok);
        CHECK(insn.length == size);
        CHECK(insn.flow == c->flow);
        if (strcmp(text, c->text) != 0 || !ok || insn.length != size) {
            fprintf(stderr, "  %s: got \"%s\" (length %u), expected \"%s\"\n", c->hex, text,
                    (unsigned)insn.length, c->text);
        }
        CHECK_STR(text, c->text);
    }
}

static void test_invalid(void)
{
    for (size_t i = 0; i < sizeof k_invalid / sizeof k_invalid[0]; ++i) {
        uint8_t bytes[16];
        const size_t size = parse_hex(k_invalid[i], bytes, sizeof bytes);
        v2_m68k_insn insn;
        const bool ok = v2_m68k_decode(bytes, size, 0x1000, &insn);

        /* "4C980001" is movem.l (a0)+,d0: valid, kept as a control case. */
        if (strcmp(k_invalid[i], "4C980001") == 0) {
            CHECK(ok && insn.length == 4);
            continue;
        }
        if (ok) {
            fprintf(stderr, "  %s: decoded as valid\n", k_invalid[i]);
        }
        CHECK(!ok);
        CHECK(insn.mnemonic == V2_OP_INVALID && insn.flow == V2_FLOW_INVALID && insn.length == 2);
    }
}

static void test_details(void)
{
    uint8_t bytes[16];
    v2_m68k_insn insn;
    size_t size;

    /* Targets, PC-relative effective addresses, registers. */
    size = parse_hex("4EBA0010", bytes, sizeof bytes);
    CHECK(v2_m68k_decode(bytes, size, 0x80000, &insn));
    CHECK(insn.has_target && insn.target == 0x80012);
    CHECK((insn.regs_read & V2_M68K_REG_SP) != 0 && (insn.regs_written & V2_M68K_REG_SP) != 0);

    size = parse_hex("4EF8FFFE", bytes, sizeof bytes);
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn));
    CHECK(insn.has_target && insn.target == 0xFFFFFE);

    size = parse_hex("2219", bytes, sizeof bytes); /* move.l (a1)+,d1 */
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn));
    CHECK(insn.regs_read == V2_M68K_REG_A(1));
    CHECK(insn.regs_written == (V2_M68K_REG_A(1) | V2_M68K_REG_D(1)));
    CHECK(insn.op[0].access == V2_ACC_READ && insn.op[1].access == V2_ACC_WRITE);

    size = parse_hex("D1B00800", bytes, sizeof bytes); /* add.l d0,0(a0,d0.l) */
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn));
    CHECK(insn.op[1].access == V2_ACC_RW && insn.op[1].index == 0 && insn.op[1].index_long);
    CHECK(insn.regs_read == (V2_M68K_REG_D(0) | V2_M68K_REG_A(0)) && insn.regs_written == 0);

    size = parse_hex("4CDF0101", bytes, sizeof bytes); /* movem.l (sp)+,d0/a0 */
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn));
    CHECK(insn.regs_written == (V2_M68K_REG_D(0) | V2_M68K_REG_A(0) | V2_M68K_REG_SP));

    size = parse_hex("46FC2700", bytes, sizeof bytes);
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn) && insn.privileged);
    size = parse_hex("40C0", bytes, sizeof bytes); /* move from sr: user mode on the 68000 */
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn) && !insn.privileged);

    /* Bits the 68000 ignores. */
    size = parse_hex("0000FF01", bytes, sizeof bytes); /* ori.b with a non-zero upper byte */
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn) && insn.noncanonical);
    size = parse_hex("10300104", bytes, sizeof bytes); /* index word with bit 8 set */
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn) && insn.noncanonical);
    size = parse_hex("10301004", bytes, sizeof bytes);
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn) && !insn.noncanonical);

    /* An odd PC never holds an instruction. */
    size = parse_hex("4E75", bytes, sizeof bytes);
    CHECK(!v2_m68k_decode(bytes, size, 0x1001, &insn));

    /* Position of each operand's extension words. */
    size = parse_hex("23FC0001000200030004", bytes, sizeof bytes); /* move.l #imm,(abs).l */
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn));
    CHECK(insn.op[0].ext == 2 && insn.op[1].ext == 6);
    size = parse_hex("21E800100020", bytes, sizeof bytes); /* move.l $10(a0),($20).w */
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn));
    CHECK(insn.op[0].ext == 2 && insn.op[1].ext == 4);
    size = parse_hex("7001", bytes, sizeof bytes); /* moveq: value in the operation word */
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn) && insn.op[0].ext == 0);
    size = parse_hex("0C790010000A0000", bytes, sizeof bytes); /* cmpi.w #$10,($A0000).l */
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn));
    CHECK(insn.op[0].ext == 2 && insn.op[1].ext == 4);
    size = parse_hex("4CF900030008000C", bytes, sizeof bytes); /* movem.l ($8000C).l,d0-d1 */
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn));
    CHECK(insn.op[0].mode == V2_AM_ABS_L && insn.op[0].ext == 4 && insn.op[1].ext == 2);
    size = parse_hex("08390004000E8001", bytes, sizeof bytes); /* btst #4,($E8001).l */
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn));
    CHECK(insn.op[0].ext == 2 && insn.op[1].ext == 4);
    size = parse_hex("6000FFFE", bytes, sizeof bytes);
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn) && insn.op[0].ext == 2);
    size = parse_hex("60FE", bytes, sizeof bytes);
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn) && insn.op[0].ext == 0);
    size = parse_hex("51C8FFFE", bytes, sizeof bytes);
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn) && insn.op[1].ext == 2);
    size = parse_hex("01880002", bytes, sizeof bytes); /* movep.w d0,2(a0) */
    CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn) && insn.op[1].ext == 2);
}

static bool symbol_test(void *context, const v2_m68k_insn *insn, unsigned operand, uint32_t value,
                        char *out, size_t capacity)
{
    (void)context;
    (void)insn;
    (void)operand;
    if (value == 0x1012) {
        snprintf(out, capacity, "loop");
        return true;
    }
    return false;
}

/* Every operation word, followed by zero or 0xFF extension words, decodes without overflow. */
static void test_exhaustive(void)
{
    unsigned valid = 0;
    unsigned bad_length = 0;
    unsigned bad_text = 0;

    for (unsigned filler = 0; filler < 2; ++filler) {
        for (unsigned op = 0; op < 0x10000; ++op) {
            uint8_t bytes[V2_M68K_MAX_LENGTH];
            v2_m68k_insn insn;
            char text[160];
            size_t length;

            memset(bytes, filler ? 0xFF : 0x00, sizeof bytes);
            bytes[0] = (uint8_t)(op >> 8);
            bytes[1] = (uint8_t)op;
            if (v2_m68k_decode(bytes, sizeof bytes, 0x10000, &insn)) {
                ++valid;
            }
            if (insn.length < 2 || insn.length > V2_M68K_MAX_LENGTH || (insn.length & 1u) != 0) {
                ++bad_length;
            }
            length = v2_m68k_format(&insn, text, sizeof text, NULL, NULL);
            if (length == 0 || length >= sizeof text || strlen(text) != length) {
                ++bad_text;
            }
        }
    }
    CHECK(bad_length == 0);
    CHECK(bad_text == 0);
    CHECK(valid > 2 * 30000 && valid < 2 * 65536);
    printf("m68k: %u of %u operation words decode as valid instructions\n", valid, 2u * 0x10000);

    {
        uint8_t bytes[16];
        v2_m68k_insn insn;
        char text[64];
        const size_t size = parse_hex("61000010", bytes, sizeof bytes);

        CHECK(v2_m68k_decode(bytes, size, 0x1000, &insn));
        v2_m68k_format(&insn, text, sizeof text, symbol_test, NULL);
        CHECK_STR(text, "bsr.w loop");
        /* Truncated output stays NUL-terminated and reports the full length. */
        CHECK(v2_m68k_format(&insn, text, 4, symbol_test, NULL) == strlen("bsr.w loop"));
        CHECK(strlen(text) == 3);
    }
}

void test_m68k(void)
{
    test_cases();
    test_invalid();
    test_details();
    test_exhaustive();
}
