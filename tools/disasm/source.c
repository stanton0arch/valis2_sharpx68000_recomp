/*
 * Reassemblable sources: one per module, in the Motorola syntax of vasm.
 *
 * The source of a .Z program assembles with -Fbin into the .Z file itself: the
 * 28-byte header is written as data, at the address that puts the text at the
 * load address, and the bss labels are equates (the bss is not stored in the
 * file). The source of a .X program assembles with -Fxfile into the .X file:
 * vasm writes the header and builds the relocation table from the symbols
 * used in 32-bit fields, so every relocated long of the original is written as
 * a symbol and every other value as a number.
 *
 * References to the module itself go through labels, so that code and data
 * can be moved. An address without a label of its own (inside an instruction,
 * past the end of the program) is written as the nearest label before it plus
 * an offset. In .Z programs, which carry no relocation information, a number
 * becomes a symbol when it is a branch target, a PC-relative or absolute
 * address of the program, a long pointer found by the analysis, a long
 * immediate that loads or compares the address of a label, or one added to
 * or subtracted from a value that is the address of a data label.
 *
 * Encodings an assembler would not reproduce (bits the 68000 ignores, opcodes
 * $Axxx and $Fxxx) are written as dc.w, with the instruction in a comment.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"
#include "base/compiler.h"
#include "base/fs.h"
#include "base/log.h"
#include "disasm/disasm.h"
#include "extract/sjis.h"
#include "v2_version.h"

#define LOG_TAG "source"

enum {
    MNEMONIC_COLUMN = 8,
    OPERAND_WIDTH = 32,
    LABEL_COMMENT_COLUMN = 40,
    RAW_WORDS_PER_LINE = 8,
    SYMBOL_CAPACITY = LABEL_CAPACITY + 16
};

typedef struct source_ctx {
    const analysis *a;
    size_t index;
    const module *m;
    FILE *f;
    bool relocatable; /* .X program */
    uint32_t *labels; /* addresses that carry a label, ascending */
    size_t label_count;
    uint8_t *relocs_written; /* one per image byte: relocation written as a symbol */
    unsigned problems;
} source_ctx;

static void problem(source_ctx *s, uint32_t address, const char *format, ...)
    V2_PRINTF_LIKE(3, 4);

static void problem(source_ctx *s, uint32_t address, const char *format, ...)
{
    char text[256];
    va_list args;

    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    ++s->problems;
    V2_LOGW(LOG_TAG, "%s $%06X: %s", s->m->name, (unsigned)address, text);
}

/* ---------------------------------------------------------------------------------------------
 * Symbols
 */

static bool collect_labels(source_ctx *s)
{
    const module *m = s->m;
    size_t count = 0;
    char label[LABEL_CAPACITY];

    for (uint32_t p = m->base; p < m->end; ++p) {
        count += listing_label(m, p, label, sizeof label) ? 1u : 0u;
    }
    s->labels = malloc((count > 0 ? count : 1) * sizeof *s->labels);
    if (s->labels == NULL) {
        return false;
    }
    for (uint32_t p = m->base; p < m->end; ++p) {
        if (listing_label(m, p, label, sizeof label)) {
            s->labels[s->label_count++] = p;
        }
    }
    return true;
}

/* Greatest labelled address at or below address, or false. */
static bool label_at_or_before(const source_ctx *s, uint32_t address, uint32_t *found)
{
    size_t low = 0;
    size_t high = s->label_count;

    while (low < high) {
        const size_t mid = low + (high - low) / 2;

        if (s->labels[mid] <= address) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }
    if (low == 0) {
        return false;
    }
    *found = s->labels[low - 1];
    return true;
}

static void put_offset(char *out, size_t capacity, const char *name, int64_t offset)
{
    const uint64_t magnitude = offset < 0 ? (uint64_t)-offset : (uint64_t)offset;

    if (offset == 0) {
        snprintf(out, capacity, "%s", name);
    } else if (magnitude < 10) {
        snprintf(out, capacity, "%s%c%u", name, offset < 0 ? '-' : '+', (unsigned)magnitude);
    } else {
        snprintf(out, capacity, "%s%c$%X", name, offset < 0 ? '-' : '+', (unsigned)magnitude);
    }
}

/*
 * Symbol of an address of the module: its label, or the closest label or
 * section boundary below it plus an offset. Addresses before the module are
 * written from text_start, addresses after it from bss_end.
 */
static void symbol_of(const source_ctx *s, uint32_t address, char *out, size_t capacity)
{
    const module *m = s->m;
    static const char *const order[] = {"text_start", "data_start", "bss_start", "bss_end"};
    const uint32_t bounds[] = {m->base, m->text_end, m->data_end, m->end};
    uint32_t best = 0;
    const char *best_name = NULL;
    char label[LABEL_CAPACITY];
    uint32_t found;

    if (address < m->base) {
        put_offset(out, capacity, "text_start", -(int64_t)(m->base - address));
        return;
    }
    if (address >= m->end) {
        put_offset(out, capacity, "bss_end", (int64_t)(address - m->end));
        return;
    }
    if (label_at_or_before(s, address, &found) && listing_label(m, found, label, sizeof label)) {
        best = found;
        best_name = label;
    }
    for (size_t i = 0; i < V2_ARRAY_COUNT(bounds); ++i) {
        if (bounds[i] <= address && (best_name == NULL || bounds[i] > best)) {
            best = bounds[i];
            best_name = order[i];
        }
    }
    put_offset(out, capacity, best_name, (int64_t)(address - best));
}

/* Range of addresses written as symbols: the module, and the address just past its end. */
static bool in_module_range(const module *m, uint32_t value)
{
    return value >= m->base && value <= m->end;
}

static bool relocated_long(const module *m, uint32_t address)
{
    return (attr_at(m, address) & ATTR_RELOC) != 0;
}

/* True when the operand is a long field that a relocation may patch. */
static bool long_field(const v2_m68k_insn *insn, const v2_m68k_operand *o)
{
    return o->ext != 0 && (o->mode == V2_AM_ABS_L || (o->mode == V2_AM_IMM && insn->size == V2_SIZE_L));
}

static bool loads_address(const v2_m68k_insn *insn)
{
    switch (insn->mnemonic) {
    case V2_OP_MOVE:
    case V2_OP_MOVEA:
    case V2_OP_CMP:
    case V2_OP_CMPA:
    case V2_OP_CMPI:
        return true;
    default:
        return false;
    }
}

/* Instructions that add the immediate to, or take it from, a value: base + index computations. */
static bool offsets_address(const v2_m68k_insn *insn)
{
    switch (insn->mnemonic) {
    case V2_OP_ADD:
    case V2_OP_ADDA:
    case V2_OP_ADDI:
    case V2_OP_SUB:
    case V2_OP_SUBA:
    case V2_OP_SUBI:
        return true;
    default:
        return false;
    }
}

/* Whether the long field of an operand is written as a symbol. */
static bool symbolic_field(const source_ctx *s, const v2_m68k_insn *insn, const v2_m68k_operand *o)
{
    const module *m = s->m;
    char label[LABEL_CAPACITY];

    if (s->relocatable) {
        return long_field(insn, o) && relocated_long(m, insn->pc + o->ext);
    }
    if (o->value != (o->value & V2_M68K_ADDRESS_MASK) || !in_module_range(m, o->value)) {
        return false;
    }
    if (o->mode == V2_AM_ABS_L) {
        return true;
    }
    if (o->mode != V2_AM_IMM || insn->size != V2_SIZE_L || o->ext == 0 ||
        !listing_label(m, o->value, label, sizeof label)) {
        return false;
    }
    /*
     * Added or subtracted, the value is taken for an address only when it is
     * the one of a data label: strides such as $80000 (a graphic page) equal
     * the address of code in some programs.
     */
    return loads_address(insn) ||
           (offsets_address(insn) && (attr_at(m, o->value) & ATTR_INSN) == 0);
}

static bool symbolize(void *context, const v2_m68k_insn *insn, unsigned operand, uint32_t value,
                      char *out, size_t capacity)
{
    source_ctx *s = context;
    const module *m = s->m;
    const v2_m68k_operand *o = &insn->op[operand];

    switch (o->mode) {
    case V2_AM_TARGET:
    case V2_AM_PC_DISP:
    case V2_AM_PC_INDEX:
        if (!in_module_range(m, value)) {
            return false; /* checked by check_instruction() for .X programs */
        }
        symbol_of(s, value, out, capacity);
        return true;
    case V2_AM_ABS_L:
    case V2_AM_IMM:
        if (!symbolic_field(s, insn, o)) {
            return false;
        }
        symbol_of(s, value & V2_M68K_ADDRESS_MASK, out, capacity);
        return true;
    default:
        return false;
    }
}

/* ---------------------------------------------------------------------------------------------
 * Output helpers
 */

static void put_line(source_ctx *s, const char *mnemonic, const char *operands, const char *comment)
{
    if (comment != NULL && comment[0] != '\0') {
        fprintf(s->f, "%*s%-8s %-*s ; %s\n", MNEMONIC_COLUMN, "", mnemonic, OPERAND_WIDTH, operands,
                comment);
    } else if (operands[0] != '\0') {
        fprintf(s->f, "%*s%-8s %s\n", MNEMONIC_COLUMN, "", mnemonic, operands);
    } else {
        fprintf(s->f, "%*s%s\n", MNEMONIC_COLUMN, "", mnemonic);
    }
}

static void put_label(source_ctx *s, uint32_t address)
{
    const module *m = s->m;
    const uint16_t at = attr_at(m, address);
    char label[LABEL_CAPACITY];
    char xrefs[COMMENT_CAPACITY];
    char comment[COMMENT_CAPACITY + 64] = "";

    if (!listing_label(m, address, label, sizeof label)) {
        return;
    }
    if (address == m->entry) {
        snprintf(comment, sizeof comment, "program entry point");
    } else {
        listing_xrefs(m, address, xrefs, sizeof xrefs);
        if ((at & ATTR_INSN) != 0 && attr_confidence(at) != CONF_PROVEN) {
            snprintf(comment, sizeof comment, "probable code (%s)%s%s",
                     attr_confidence(at) == CONF_POINTER ? "code pointer found in data"
                                                         : "jump table of guessed size",
                     xrefs[0] != '\0' ? "; " : "", xrefs);
        } else {
            snprintf(comment, sizeof comment, "%s", xrefs);
        }
    }
    if (comment[0] != '\0') {
        fprintf(s->f, "%s:%*s; %s\n", label,
                (int)(LABEL_COMMENT_COLUMN > strlen(label) + 1 ? LABEL_COMMENT_COLUMN - strlen(label) - 1
                                                               : 1),
                "", comment);
    } else {
        fprintf(s->f, "%s:\n", label);
    }
}

static void put_hex_bytes(char *out, size_t capacity, const uint8_t *p, uint32_t count)
{
    size_t length = 0;

    out[0] = '\0';
    for (uint32_t i = 0; i < count && length < capacity; ++i) {
        length += (size_t)snprintf(out + length, capacity - length, "%s$%02X", i > 0 ? "," : "",
                                   p[i]);
    }
}

/* ---------------------------------------------------------------------------------------------
 * Instructions
 */

/*
 * Bytes of an instruction written as dc.w, the long fields that hold an
 * address of the module written as dc.l with a symbol.
 */
static void put_raw_instruction(source_ctx *s, const v2_m68k_insn *insn, const char *comment)
{
    const module *m = s->m;
    const uint8_t *p = m->image + (insn->pc - m->base);
    char words[RAW_WORDS_PER_LINE * 6 + 1] = "";
    size_t length = 0;
    unsigned in_line = 0;
    bool commented = false;

    for (unsigned k = 0; k < insn->length;) {
        const v2_m68k_operand *field = NULL;

        for (unsigned i = 0; i < insn->operand_count; ++i) {
            const v2_m68k_operand *o = &insn->op[i];

            if (o->ext == k && long_field(insn, o) && k + 4 <= insn->length &&
                symbolic_field(s, insn, o)) {
                field = o;
            }
        }
        if (s->relocatable && field == NULL && relocated_long(m, insn->pc + k)) {
            problem(s, insn->pc + k, "relocated long inside an instruction, not on an operand");
        }
        if (field != NULL) {
            char symbol[SYMBOL_CAPACITY];

            if (in_line > 0) {
                put_line(s, "dc.w", words, commented ? NULL : comment);
                commented = true;
                length = 0;
                in_line = 0;
                words[0] = '\0';
            }
            symbol_of(s, field->value & V2_M68K_ADDRESS_MASK, symbol, sizeof symbol);
            put_line(s, "dc.l", symbol, commented ? NULL : comment);
            commented = true;
            if (s->relocatable) {
                s->relocs_written[insn->pc + k - m->base] = 1;
            }
            k += 4;
            continue;
        }
        length += (size_t)snprintf(words + length, sizeof words - length, "%s$%04X",
                                   in_line > 0 ? "," : "", v2_read_be16(p + k));
        ++in_line;
        k += 2;
        if (in_line == RAW_WORDS_PER_LINE) {
            put_line(s, "dc.w", words, commented ? NULL : comment);
            commented = true;
            length = 0;
            in_line = 0;
            words[0] = '\0';
        }
    }
    if (in_line > 0) {
        put_line(s, "dc.w", words, commented ? NULL : comment);
    }
}

/*
 * In a .X program every relocated long inside an instruction must be one of
 * its long operands, and every operand must stay inside the program; otherwise
 * the instruction is written as raw words.
 */
static bool check_instruction(source_ctx *s, const v2_m68k_insn *insn)
{
    const module *m = s->m;

    for (unsigned k = 2; k < insn->length; k += 2) {
        bool on_operand = false;

        if ((attr_at(m, insn->pc + k) & ATTR_RELOC_WORD) != 0) {
            problem(s, insn->pc + k, "16-bit relocation, which vasm cannot produce");
            return false;
        }
        if (!relocated_long(m, insn->pc + k)) {
            continue;
        }
        for (unsigned i = 0; i < insn->operand_count; ++i) {
            on_operand |= insn->op[i].ext == k && long_field(insn, &insn->op[i]);
        }
        if (!on_operand) {
            return false;
        }
    }
    for (unsigned i = 0; i < insn->operand_count; ++i) {
        const v2_m68k_operand *o = &insn->op[i];

        if ((o->mode == V2_AM_TARGET || o->mode == V2_AM_PC_DISP || o->mode == V2_AM_PC_INDEX) &&
            !in_module_range(m, o->value)) {
            problem(s, insn->pc, "PC-relative reference to $%06X, outside the program",
                    (unsigned)o->value);
            return false;
        }
    }
    return true;
}

static void put_instruction(source_ctx *s, const v2_m68k_insn *insn)
{
    const module *m = s->m;
    char mnemonic[16];
    char operands[256];
    char comment[COMMENT_CAPACITY];
    char text[COMMENT_CAPACITY + 320];
    const bool encodable = !insn->noncanonical && insn->mnemonic != V2_OP_INVALID &&
                           insn->mnemonic != V2_OP_LINEA && insn->mnemonic != V2_OP_LINEF;

    listing_describe(s->a, s->index, insn->pc, comment, sizeof comment);
    if (encodable && (!s->relocatable || check_instruction(s, insn))) {
        v2_m68k_format_mnemonic(insn, mnemonic, sizeof mnemonic);
        v2_m68k_format_operands(insn, operands, sizeof operands, symbolize, s);
        put_line(s, mnemonic, operands, comment);
        if (s->relocatable) {
            for (unsigned i = 0; i < insn->operand_count; ++i) {
                const v2_m68k_operand *o = &insn->op[i];

                if (long_field(insn, o) && relocated_long(m, insn->pc + o->ext)) {
                    s->relocs_written[insn->pc + o->ext - m->base] = 1;
                }
            }
        }
        return;
    }
    if (insn->mnemonic == V2_OP_LINEA || insn->mnemonic == V2_OP_LINEF) {
        snprintf(text, sizeof text, "%s", comment[0] != '\0' ? comment : "unimplemented opcode");
    } else {
        /* The comment tells why (non-canonical encoding). */
        v2_m68k_format(insn, operands, sizeof operands, symbolize, s);
        snprintf(text, sizeof text, "%s%s%s", operands, comment[0] != '\0' ? "; " : "", comment);
    }
    put_raw_instruction(s, insn, text);
}

/* ---------------------------------------------------------------------------------------------
 * Data
 */

/* Labels inside an item that has to stay whole, defined from the location counter after it. */
static void put_inner_labels(source_ctx *s, uint32_t pc, uint32_t length)
{
    char label[LABEL_CAPACITY];

    for (uint32_t q = pc + 1; q < pc + length; ++q) {
        if (listing_label(s->m, q, label, sizeof label)) {
            fprintf(s->f, "%-*s equ *-%u\n", MNEMONIC_COLUMN + 8, label, (unsigned)(pc + length - q));
        }
    }
}

/* Writes the data item at pc and returns its length. */
static uint32_t put_data(source_ctx *s, uint32_t pc, uint32_t limit)
{
    const module *m = s->m;
    const uint8_t *p = m->image + (pc - m->base);
    const uint16_t at = m->attr[pc - m->base];
    const char *note = (at & ATTR_INVALID) ? "a control flow reaches these bytes" : NULL;
    char text[512];
    data_item d;

    if (s->relocatable && (at & ATTR_RELOC) != 0) {
        char symbol[SYMBOL_CAPACITY];

        if (pc + 4 > limit) {
            problem(s, pc, "relocated long across the end of a section");
        } else {
            symbol_of(s, v2_read_be32(p), symbol, sizeof symbol);
            put_line(s, "dc.l", symbol, note);
            s->relocs_written[pc - m->base] = 1;
            put_inner_labels(s, pc, 4);
            return 4;
        }
    }
    d = listing_data_item(m, pc, listing_data_break(m, pc, limit),
                          !s->relocatable && (at & ATTR_POINTER) != 0);
    switch (d.kind) {
    case DATA_POINTER: {
        const uint32_t value = v2_read_be32(p);

        if (value == (value & V2_M68K_ADDRESS_MASK) && in_module_range(m, value)) {
            symbol_of(s, value, text, sizeof text);
        } else {
            snprintf(text, sizeof text, "$%08X", (unsigned)value);
        }
        put_line(s, "dc.l", text, note);
        break;
    }
    case DATA_STRING:
        snprintf(text, sizeof text, "'%.*s'%s", (int)d.text, (const char *)p,
                 d.terminated ? ",0" : "");
        put_line(s, "dc.b", text, note);
        break;
    case DATA_SJIS: {
        uint8_t *utf8 = NULL;
        size_t utf8_size = 0;
        char comment[256];

        put_hex_bytes(text, sizeof text, p, d.length);
        if (sjis_to_utf8(p, d.text, false, &utf8, &utf8_size, NULL)) {
            snprintf(comment, sizeof comment, "\"%.*s\"", (int)utf8_size, (const char *)utf8);
        } else {
            comment[0] = '\0';
        }
        free(utf8);
        put_line(s, "dc.b", text, comment);
        break;
    }
    case DATA_BYTES:
        put_hex_bytes(text, sizeof text, p, d.length);
        put_line(s, "dc.b", text, note);
        break;
    }
    return d.length;
}

/* ---------------------------------------------------------------------------------------------
 * Sections
 */

static void put_header_comment(source_ctx *s)
{
    const module *m = s->m;
    const char *extension = s->relocatable ? "X" : "Z";

    fprintf(s->f, "; =========================================================================\n");
    fprintf(s->f, "; %s: disk %u, %s (%s program%s)\n", m->name, m->disk, m->path,
            v2_exe_format_name(m->exe.format), m->packed ? ", packed .A68 file" : "");
    fprintf(s->f, ";\n; Reassemblable source, generated by valis2_disasm %s. Assembled with\n",
            V2_VERSION_STRING);
    fprintf(s->f, "; vasm (Motorola syntax):\n;\n");
    if (s->relocatable) {
        fprintf(s->f, ";   vasmm68k_mot -quiet -no-opt -m68000 -nosym -Fxfile -o %s.%s %s.s\n",
                m->name, extension, m->name);
    } else {
        fprintf(s->f, ";   vasmm68k_mot -quiet -no-opt -m68000 -Fbin -o %s.%s %s.s\n", m->name,
                extension, m->name);
    }
    fprintf(s->f, ";\n; it gives back %s byte for byte%s.\n",
            m->packed ? "the unpacked program" : m->path,
            m->packed ? " (the contents of the .A68 file once unpacked)" : "");
    if (s->relocatable) {
        fprintf(s->f,
                "; The program is relocatable: its labels are numbered after the address\n"
                "; $%06X it is placed at for the analysis, as in the listing.\n",
                (unsigned)m->base);
    }
    fprintf(s->f, ";\n; text $%06X-$%06X, data $%06X-$%06X, bss $%06X-$%06X\n", (unsigned)m->base,
            (unsigned)m->text_end, (unsigned)m->text_end, (unsigned)m->data_end,
            (unsigned)m->data_end, (unsigned)m->end);
    fprintf(s->f,
            "; Labels: sub_ routines, ent_ other entry points (handlers, table entries),\n"
            "; loc_ jump targets, dat_ data, bss_ bss; the number is the address.\n");
    fprintf(s->f, "; =========================================================================\n\n");
}

/* The 28-byte .Z header, as data placed just below the load address. */
static void put_z_header(source_ctx *s)
{
    const module *m = s->m;
    const uint8_t *h = m->header;
    char text[64];

    fprintf(s->f, "%*s%-8s $%06X\n\n", MNEMONIC_COLUMN, "", "org",
            (unsigned)(m->base - V2_EXE_Z_HEADER_SIZE));
    fprintf(s->f, "header:\n");
    put_line(s, "dc.w", "$601A", ".Z program (a bra.s over the header)");
    put_line(s, "dc.l", "data_start-text_start", "text size");
    put_line(s, "dc.l", "bss_start-data_start", "data size");
    put_line(s, "dc.l", "bss_end-bss_start", "bss size");
    snprintf(text, sizeof text, "$%08X,$%08X", (unsigned)v2_read_be32(h + 14),
             (unsigned)v2_read_be32(h + 18));
    put_line(s, "dc.l", text, "reserved");
    put_line(s, "dc.l", "text_start", "load address");
    snprintf(text, sizeof text, "$%04X", (unsigned)v2_read_be16(h + 26));
    put_line(s, "dc.w", text, NULL);
    fputc('\n', s->f);
    if (v2_read_be16(h) != 0x601A || v2_read_be32(h + 22) != m->base) {
        problem(s, m->base, "unexpected .Z header");
    }
}

/* Header fields vasm writes on its own: they must have the values it gives them. */
static void check_x_header(source_ctx *s)
{
    const module *m = s->m;
    const v2_exe_info *x = &m->exe;

    if (m->header[2] != 0 || x->load_mode != 0 || x->base != 0 || x->entry != x->base) {
        problem(s, m->base, "header fields vasm does not write (load mode %u, base $%X, entry $%X)",
                x->load_mode, (unsigned)x->base, (unsigned)x->entry);
    }
    if (x->symbol_size != 0 || x->debug_size != 0 || x->bind_offset != 0 ||
        x->trailing_bytes != 0) {
        problem(s, m->base, "symbols, debug information or trailing bytes in the file");
    }
    for (size_t i = V2_EXE_X_HEADER_SIZE - 20; i < V2_EXE_X_HEADER_SIZE; ++i) {
        if (m->header[i] != 0) {
            problem(s, m->base, "non-zero reserved header bytes");
            break;
        }
    }
}

static void put_text_and_data(source_ctx *s)
{
    const module *m = s->m;
    uint32_t pc = m->base;

    if (s->relocatable) {
        fprintf(s->f, "%*s%-8s text,code\n\n", MNEMONIC_COLUMN, "", "section");
    }
    fprintf(s->f, "text_start:\n");
    while (pc < m->data_end) {
        const uint16_t at = m->attr[pc - m->base];

        if (pc == m->text_end) {
            fputc('\n', s->f);
            if (s->relocatable) {
                fprintf(s->f, "%*s%-8s data,data\n\n", MNEMONIC_COLUMN, "", "section");
            } else {
                fprintf(s->f, "; ---- data section\n\n");
            }
            fprintf(s->f, "data_start:\n");
        }
        if ((at & ATTR_INSN) != 0) {
            v2_m68k_insn insn;

            v2_m68k_decode(m->image + (pc - m->base), m->data_end - pc, pc, &insn);
            if ((at & (ATTR_FUNC | ATTR_ENTRY)) != 0) {
                fputc('\n', s->f);
            }
            put_label(s, pc);
            put_instruction(s, &insn);
            pc += insn.length;
            if (insn.flow == V2_FLOW_RETURN || insn.flow == V2_FLOW_JUMP ||
                insn.flow == V2_FLOW_JUMP_INDIRECT) {
                fputc('\n', s->f);
            }
            continue;
        }
        put_label(s, pc);
        pc += put_data(s, pc, pc < m->text_end ? m->text_end : m->data_end);
    }
    if (m->text_end == m->data_end) {
        if (s->relocatable) {
            fprintf(s->f, "\n%*s%-8s data,data\n\n", MNEMONIC_COLUMN, "", "section");
        }
        fprintf(s->f, "data_start:\n");
    }
}

static void put_bss(source_ctx *s)
{
    const module *m = s->m;
    uint32_t start = m->data_end;
    char label[LABEL_CAPACITY];

    fputc('\n', s->f);
    if (s->relocatable) {
        fprintf(s->f, "%*s%-8s bss,bss\n\n", MNEMONIC_COLUMN, "", "section");
        fprintf(s->f, "bss_start:\n");
        for (uint32_t p = m->data_end + 1; p <= m->end; ++p) {
            if (p == m->end || (m->attr[p - m->base] & ATTR_LABEL) != 0) {
                char size[16];

                put_label(s, start);
                snprintf(size, sizeof size, "%u", (unsigned)(p - start));
                put_line(s, "ds.b", size, NULL);
                start = p;
            }
        }
        fprintf(s->f, "bss_end:\n");
        return;
    }
    fprintf(s->f, "; ---- bss section: not stored in the file, cleared when the program is loaded\n\n");
    fprintf(s->f, "bss_start:\n\n");
    for (uint32_t p = m->data_end; p < m->end; ++p) {
        if (listing_label(m, p, label, sizeof label)) {
            uint32_t next = p + 1;
            char value[SYMBOL_CAPACITY];

            while (next < m->end && !listing_label(m, next, value, sizeof value)) {
                ++next;
            }
            put_offset(value, sizeof value, "bss_start", (int64_t)(p - m->data_end));
            fprintf(s->f, "%-*s equ %-*s ; %u byte%s\n", MNEMONIC_COLUMN + 16, label,
                    OPERAND_WIDTH - 8, value, (unsigned)(next - p), next - p == 1 ? "" : "s");
        }
    }
    {
        char value[SYMBOL_CAPACITY];

        put_offset(value, sizeof value, "bss_start", (int64_t)(m->end - m->data_end));
        fprintf(s->f, "%-*s equ %s\n", MNEMONIC_COLUMN + 16, "bss_end", value);
    }
}

/* Every relocation of the file must have been written as a symbol. */
static void check_relocations(source_ctx *s)
{
    const module *m = s->m;

    for (uint32_t p = m->base; p < m->data_end; ++p) {
        if ((m->attr[p - m->base] & ATTR_RELOC) != 0 && !s->relocs_written[p - m->base]) {
            problem(s, p, "relocation not written as a symbol");
        }
    }
}

bool source_write(const analysis *a, size_t module_index, const char *path, unsigned *problems)
{
    source_ctx s;
    bool ok;

    memset(&s, 0, sizeof s);
    s.a = a;
    s.index = module_index;
    s.m = &a->modules[module_index];
    s.relocatable = s.m->exe.format == V2_EXE_X;
    *problems = 0;
    if (!collect_labels(&s) ||
        (s.relocs_written = calloc((size_t)(s.m->end - s.m->base) + 1, 1)) == NULL) {
        free(s.labels);
        return false;
    }
    s.f = v2_fs_open(path, "wb");
    if (s.f == NULL) {
        free(s.labels);
        free(s.relocs_written);
        return false;
    }
    put_header_comment(&s);
    if (s.relocatable) {
        check_x_header(&s);
        if (s.m->exe.reloc_word_count != 0) {
            problem(&s, s.m->base, "%zu 16-bit relocations, which vasm cannot produce",
                    s.m->exe.reloc_word_count);
        }
    } else {
        put_z_header(&s);
    }
    put_text_and_data(&s);
    put_bss(&s);
    fprintf(s.f, "\n%*send\n", MNEMONIC_COLUMN, "");
    if (s.relocatable) {
        check_relocations(&s);
    }
    ok = ferror(s.f) == 0;
    ok &= fclose(s.f) == 0;
    free(s.labels);
    free(s.relocs_written);
    *problems = s.problems;
    return ok;
}
