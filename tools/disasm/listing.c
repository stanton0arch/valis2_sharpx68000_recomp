/*
 * Listings: one annotated disassembly per module, and the symbol table.
 *
 * Labels are derived from the analysis: sub_ for call targets, ent_ for other
 * entry points (handlers, table entries), loc_ for jump and branch targets,
 * dat_ for referenced data and bss_ for referenced bss. The number is the
 * address in the analysis address space.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"
#include "base/compiler.h"
#include "base/fs.h"
#include "disasm/disasm.h"
#include "extract/sjis.h"
#include "v2_version.h"
#include "x68k/x68k_names.h"

enum { DATA_PER_LINE = 16, STRING_PER_LINE = 48, SJIS_PER_LINE = 24, XREFS_SHOWN = 8 };

/* Name given to an address by a hint, or NULL. */
static const char *given_name(const module *m, uint32_t address)
{
    size_t low = 0;
    size_t high = m->name_count;

    while (low < high) {
        const size_t mid = low + (high - low) / 2;

        if (m->names[mid].address < address) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }
    return (low < m->name_count && m->names[low].address == address) ? m->names[low].name : NULL;
}

bool listing_label(const module *m, uint32_t address, char *out, size_t capacity)
{
    const uint16_t at = attr_at(m, address);
    const char *prefix;
    const char *name;

    if (!module_contains(m, address) || (at & (ATTR_LABEL | ATTR_FUNC | ATTR_ENTRY)) == 0) {
        return false;
    }
    if ((at & ATTR_CODE) != 0 && (at & ATTR_INSN) == 0) {
        return false; /* inside an instruction */
    }
    name = given_name(m, address);
    if (name != NULL) {
        snprintf(out, capacity, "%s", name);
        return true;
    }
    if (at & ATTR_INSN) {
        prefix = (at & ATTR_FUNC) ? "sub" : ((at & ATTR_ENTRY) ? "ent" : "loc");
    } else if (address >= m->data_end) {
        prefix = "bss";
    } else {
        prefix = "dat";
    }
    snprintf(out, capacity, "%s_%06X", prefix, (unsigned)address);
    return true;
}

typedef struct listing_ctx {
    const analysis *a;
    const module *m;
} listing_ctx;

static bool symbolize(void *context, const v2_m68k_insn *insn, unsigned operand, uint32_t value,
                      char *out, size_t capacity)
{
    const listing_ctx *l = context;
    const module *m = l->m;
    const v2_m68k_operand *o = &insn->op[operand];
    const uint32_t address = value & V2_M68K_ADDRESS_MASK;

    if (o->mode == V2_AM_IMM) {
        if (insn->size != V2_SIZE_L || value != address || !module_contains(m, address)) {
            return false;
        }
        if (m->exe.format == V2_EXE_X) {
            if ((attr_at(m, insn->pc + 2) & ATTR_RELOC) == 0) {
                return false;
            }
        } else if (insn->mnemonic != V2_OP_MOVE && insn->mnemonic != V2_OP_MOVEA &&
                   insn->mnemonic != V2_OP_CMPA && insn->mnemonic != V2_OP_CMP &&
                   insn->mnemonic != V2_OP_CMPI) {
            return false;
        }
    }
    return listing_label(m, address, out, capacity);
}

/* ---------------------------------------------------------------------------------------------
 * Comments
 */

typedef struct comment {
    char text[COMMENT_CAPACITY];
    size_t length;
} comment;

static void comment_add(comment *c, const char *format, ...) V2_PRINTF_LIKE(2, 3);

static void comment_add(comment *c, const char *format, ...)
{
    va_list args;
    int n;

    if (c->length + 4 >= sizeof c->text) {
        return;
    }
    if (c->length > 0) {
        memcpy(c->text + c->length, "; ", 3);
        c->length += 2;
    }
    va_start(args, format);
    n = vsnprintf(c->text + c->length, sizeof c->text - c->length, format, args);
    va_end(args);
    if (n > 0) {
        c->length += (size_t)n;
        if (c->length >= sizeof c->text) {
            c->length = sizeof c->text - 1;
        }
    }
}

static size_t first_event(const analysis *a, size_t module_index, uint32_t pc)
{
    size_t low = 0;
    size_t high = a->event_count;

    while (low < high) {
        const size_t mid = low + (high - low) / 2;
        const event *e = &a->events[mid];

        if (e->module < module_index || (e->module == module_index && e->pc < pc)) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }
    return low;
}

static void describe_args(comment *c, const event *e, const char *const names[EVENT_ARGS])
{
    char text[128] = "";
    size_t length = 0;

    for (unsigned i = 0; i < EVENT_ARGS; ++i) {
        if (e->args_known & (1u << i)) {
            length += (size_t)snprintf(text + length, sizeof text - length, "%s%s=$%X",
                                       length > 0 ? " " : "", names[i], (unsigned)e->args[i]);
            if (length >= sizeof text) {
                break;
            }
        }
    }
    if (text[0] != '\0') {
        comment_add(c, "%s", text);
    }
}

static void describe_event(comment *c, const event *e)
{
    static const char *const iocs_args[EVENT_ARGS] = {"d1", "d2", "d3", "a1"};
    static const char *const trap_args[EVENT_ARGS] = {"d0", "d1", "d2", "a0"};
    static const char *const dos_args[EVENT_ARGS] = {"(sp)", "arg2", "arg3", "arg4"};
    char where[128];

    switch ((event_kind)e->kind) {
    case EV_IOCS: {
        const char *name = e->number >= 0 ? v2_iocs_name((unsigned)e->number) : NULL;

        if (e->number < 0) {
            comment_add(c, "IOCS call, D0 not known here");
        } else {
            comment_add(c, "IOCS $%02X %s", (unsigned)e->number, name != NULL ? name : "(unnamed)");
        }
        describe_args(c, e, iocs_args);
        break;
    }
    case EV_DOS: {
        const char *name = v2_dos_name((unsigned)e->number);

        comment_add(c, "DOS $FF%02X %s", (unsigned)e->number, name != NULL ? name : "(reserved)");
        if (e->text[0] != '\0') {
            comment_add(c, "\"%s\"", e->text);
        }
        describe_args(c, e, dos_args);
        break;
    }
    case EV_TRAP:
        comment_add(c, "TRAP #%d", (int)e->number);
        describe_args(c, e, trap_args);
        break;
    case EV_HARDWARE:
        v2_io_describe(e->address, where, sizeof where);
        if (e->value_known) {
            comment_add(c, "%s <- $%X", where[0] ? where : "system area", (unsigned)e->value);
        } else {
            comment_add(c, "%s", where[0] ? where : "system area");
        }
        break;
    case EV_VECTOR:
        if (e->value_known) {
            comment_add(c, "sets %s to $%06X", e->text, (unsigned)e->value);
        } else {
            comment_add(c, "sets %s", e->text);
        }
        break;
    case EV_EXTERNAL:
        comment_add(c, "$%06X: %s", (unsigned)e->address, e->text);
        break;
    case EV_INDIRECT:
        comment_add(c, "unresolved %s", e->text);
        break;
    case EV_TABLE:
        comment_add(c, "%s at $%06X", e->text, (unsigned)e->address);
        break;
    case EV_SELF_WRITE:
        comment_add(c, "self-modifying: %s", e->text);
        break;
    case EV_NONCANONICAL:
        comment_add(c, "non-canonical encoding");
        break;
    case EV_LINE_A:
        comment_add(c, "%s", e->text);
        break;
    case EV_PRIVILEGED:
    case EV_INVALID:
    case EV_CONFLICT:
        break;
    }
}

static size_t first_xref(const module *m, uint32_t to)
{
    size_t low = 0;
    size_t high = m->xref_count;

    while (low < high) {
        const size_t mid = low + (high - low) / 2;

        if (m->xrefs[mid].to < to) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }
    return low;
}

void listing_xrefs(const module *m, uint32_t address, char *out, size_t capacity)
{
    const size_t first = first_xref(m, address);
    size_t shown = 0;
    size_t total = 0;
    size_t length = 0;

    if (capacity > 0) {
        out[0] = '\0';
    }
    for (size_t j = first; j < m->xref_count && m->xrefs[j].to == address; ++j) {
        ++total;
    }
    for (size_t j = first; j < m->xref_count && m->xrefs[j].to == address && shown < XREFS_SHOWN;
         ++j, ++shown) {
        if (length < capacity) {
            length += (size_t)snprintf(out + length, capacity - length, "%s%06X %s",
                                       shown > 0 ? ", " : "", (unsigned)m->xrefs[j].from,
                                       xref_kind_name((xref_kind)m->xrefs[j].kind));
        }
    }
    if (total > shown && length < capacity) {
        snprintf(out + length, capacity - length, " (+%zu)", total - shown);
    }
}

/* True when an event of the instruction installs the vector at address (and says so). */
static bool vector_event_at(const analysis *a, size_t first, size_t module_index, uint32_t pc,
                            uint32_t address)
{
    for (size_t e = first;
         e < a->event_count && a->events[e].module == module_index && a->events[e].pc == pc; ++e) {
        if (a->events[e].kind == EV_VECTOR && a->events[e].address == address) {
            return true;
        }
    }
    return false;
}

void listing_describe(const analysis *a, size_t module_index, uint32_t pc, char *out,
                      size_t capacity)
{
    const size_t first = first_event(a, module_index, pc);
    comment c;

    memset(&c, 0, sizeof c);
    for (size_t e = first;
         e < a->event_count && a->events[e].module == module_index && a->events[e].pc == pc;
         ++e) {
        const event *ev = &a->events[e];

        if (ev->kind == EV_HARDWARE && vector_event_at(a, first, module_index, pc, ev->address)) {
            continue; /* the vector event says more */
        }
        describe_event(&c, ev);
    }
    snprintf(out, capacity, "%s", c.text);
}

static void print_label(FILE *f, const module *m, uint32_t address)
{
    char label[LABEL_CAPACITY];
    char xrefs[COMMENT_CAPACITY];

    if (!listing_label(m, address, label, sizeof label)) {
        return;
    }
    fprintf(f, "%s:", label);
    if (address == m->entry) {
        fprintf(f, "%*s; program entry point", (int)(40 - strlen(label)), "");
    } else {
        listing_xrefs(m, address, xrefs, sizeof xrefs);
        if (xrefs[0] != '\0') {
            fprintf(f, "%*s; %s", (int)(40 - strlen(label)), "", xrefs);
        }
    }
    fputc('\n', f);
}

/* ---------------------------------------------------------------------------------------------
 * Body
 */

static void print_instruction(FILE *f, const listing_ctx *l, size_t module_index, uint32_t pc,
                              const v2_m68k_insn *insn)
{
    const module *m = l->m;
    const uint16_t at = attr_at(m, pc);
    char bytes[32] = "";
    char mnemonic[16];
    char operands[192];
    char comment_text[COMMENT_CAPACITY];
    size_t length = 0;

    for (unsigned i = 0; i < insn->length; i += 2) {
        length += (size_t)snprintf(bytes + length, sizeof bytes - length, "%s%04X",
                                   i > 0 ? " " : "", v2_read_be16(m->image + (pc - m->base) + i));
    }
    v2_m68k_format_mnemonic(insn, mnemonic, sizeof mnemonic);
    v2_m68k_format_operands(insn, operands, sizeof operands, symbolize, (void *)l);
    listing_describe(l->a, module_index, pc, comment_text, sizeof comment_text);
    fprintf(f, "  %06X%c %-24s %-8s %-30s", (unsigned)pc, confidence_mark(attr_confidence(at)),
            bytes, mnemonic, operands);
    if (comment_text[0] != '\0') {
        fprintf(f, " ; %s", comment_text);
    }
    fputc('\n', f);
}

/* Characters written inside quotes: printable ASCII, except the quote and the backslash. */
static bool printable(uint8_t ch)
{
    return ch >= 0x20 && ch < 0x7F && ch != '\'' && ch != '\\';
}

/*
 * Length of the Shift-JIS text at p (whole characters only, at most max
 * bytes). Half-width katakana, double-byte characters and the X68000
 * half-width hiragana ($80 + katakana) are accepted. *japanese tells whether
 * the run reads as Japanese text rather than as bytes that happen to fit:
 * two double-byte characters at least, or six half-width characters followed
 * by a NUL.
 */
static size_t sjis_run(const uint8_t *p, size_t max, bool *japanese)
{
    size_t n = 0;
    unsigned wide = 0;
    unsigned half = 0;

    while (n < max) {
        const uint8_t ch = p[n];

        if (ch >= 0x20 && ch < 0x7F) {
            ++n;
        } else if (ch >= 0xA1 && ch <= 0xDF) {
            ++n;
            ++half;
        } else if (ch == 0x80 && n + 1 < max && p[n + 1] >= 0xA1 && p[n + 1] <= 0xDF) {
            n += 2;
            ++half;
        } else if (((ch >= 0x81 && ch <= 0x9F) || (ch >= 0xE0 && ch <= 0xFC)) && n + 1 < max &&
                   p[n + 1] >= 0x40 && p[n + 1] <= 0xFC && p[n + 1] != 0x7F) {
            n += 2;
            ++wide;
        } else {
            break;
        }
    }
    *japanese = wide >= 2 || (half >= 6 && n < max && p[n] == 0);
    return n;
}

uint32_t listing_data_break(const module *m, uint32_t pc, uint32_t limit)
{
    uint32_t q = pc + 1;

    while (q < limit) {
        const uint16_t at = m->attr[q - m->base];

        if ((at & (ATTR_CODE | ATTR_LABEL | ATTR_POINTER | ATTR_RELOC | ATTR_FUNC | ATTR_ENTRY)) !=
                0 ||
            q == m->text_end) {
            break;
        }
        ++q;
    }
    return q;
}

data_item listing_data_item(const module *m, uint32_t pc, uint32_t stop, bool pointer)
{
    const uint8_t *p = m->image + (pc - m->base);
    data_item d;
    size_t run = 0;
    bool japanese;

    memset(&d, 0, sizeof d);
    if (pointer && stop - pc >= 4) {
        d.kind = DATA_POINTER;
        d.length = 4;
        return d;
    }
    while (pc + run < stop && run < STRING_PER_LINE && printable(p[run])) {
        ++run;
    }
    if (run < 4) {
        run = sjis_run(p, stop - pc < SJIS_PER_LINE ? stop - pc : SJIS_PER_LINE, &japanese);
        d.kind = (run >= 4 && japanese) ? DATA_SJIS : DATA_BYTES;
    } else {
        d.kind = DATA_STRING;
    }
    if (d.kind == DATA_BYTES) {
        d.length = stop - pc < DATA_PER_LINE ? stop - pc : DATA_PER_LINE;
        return d;
    }
    d.text = (uint32_t)run;
    d.terminated = pc + run < stop && p[run] == 0;
    d.length = d.text + (d.terminated ? 1u : 0u);
    return d;
}

static void print_data(FILE *f, const listing_ctx *l, uint32_t pc, const data_item *d)
{
    const module *m = l->m;
    const uint8_t *p = m->image + (pc - m->base);
    const uint16_t at = m->attr[pc - m->base];
    const char flag = (at & ATTR_INVALID) ? '!' : ' ';
    char text[DATA_PER_LINE * 4 + SJIS_PER_LINE * 4 + 8];
    size_t length = 0;

    switch (d->kind) {
    case DATA_POINTER: {
        const uint32_t value = v2_read_be32(p);
        char label[LABEL_CAPACITY];

        if (listing_label(m, value, label, sizeof label)) {
            fprintf(f, "  %06X%c %-24s %-8s %s\n", (unsigned)pc, flag, "", "dc.l", label);
        } else {
            fprintf(f, "  %06X%c %-24s %-8s $%08X\n", (unsigned)pc, flag, "", "dc.l",
                    (unsigned)value);
        }
        return;
    }
    case DATA_STRING:
        fprintf(f, "  %06X%c %-24s %-8s '%.*s'%s\n", (unsigned)pc, flag, "", "dc.b", (int)d->text,
                (const char *)p, d->terminated ? ",0" : "");
        return;
    case DATA_SJIS: {
        uint8_t *utf8 = NULL;
        size_t utf8_size = 0;

        for (uint32_t i = 0; i < d->length; ++i) {
            length += (size_t)snprintf(text + length, sizeof text - length, "%s$%02X",
                                       i > 0 ? "," : "", p[i]);
        }
        fprintf(f, "  %06X%c %-24s %-8s %s", (unsigned)pc, flag, "", "dc.b", text);
        if (sjis_to_utf8(p, d->text, false, &utf8, &utf8_size, NULL)) {
            fprintf(f, "    ; \"%.*s\"", (int)utf8_size, (const char *)utf8);
        }
        free(utf8);
        fputc('\n', f);
        return;
    }
    case DATA_BYTES:
        for (uint32_t i = 0; i < d->length; ++i) {
            length += (size_t)snprintf(text + length, sizeof text - length, "%s$%02X",
                                       i > 0 ? "," : "", p[i]);
        }
        fprintf(f, "  %06X%c %-24s %-8s %s%s\n", (unsigned)pc, flag, "", "dc.b", text,
                flag == '!' ? "    ; a control flow reaches these bytes" : "");
        return;
    }
}

static void print_header(FILE *f, const module *m)
{
    const unsigned total = m->insns[CONF_PROVEN] + m->insns[CONF_TABLE] + m->insns[CONF_POINTER];

    fprintf(f, "; =========================================================================\n");
    fprintf(f, "; %s: disk %u, %s (%s%s)\n", m->name, m->disk, m->path,
            v2_exe_format_name(m->exe.format), m->packed ? ", packed .A68" : "");
    if (m->exe.format == V2_EXE_X) {
        fprintf(f,
                "; Relocatable program, placed at $%06X for the analysis (link address\n"
                "; $%06X): subtract $%06X from the addresses below to get file offsets\n"
                "; from the start of the text.\n",
                (unsigned)m->base, (unsigned)m->exe.base, (unsigned)m->base);
    } else {
        fprintf(f, "; Absolute program, loaded at $%06X.\n", (unsigned)m->base);
    }
    fprintf(f, "; text $%06X-$%06X, data $%06X-$%06X, bss $%06X-$%06X\n", (unsigned)m->base,
            (unsigned)m->text_end, (unsigned)m->text_end, (unsigned)m->data_end,
            (unsigned)m->data_end, (unsigned)m->end);
    fprintf(f, "; entry point $%06X; %u instructions, %u routines\n", (unsigned)m->entry, total,
            m->functions);
    fprintf(f,
            ";   %u proven, %u through jump tables of guessed size ('~'),\n"
            ";   %u through code pointers found in data ('?')\n",
            m->insns[CONF_PROVEN], m->insns[CONF_TABLE], m->insns[CONF_POINTER]);
    fprintf(f, ";\n");
    fprintf(f, "; Columns: address and confidence mark ('!' for data that a control flow\n"
               "; reaches), encoding, instruction, comment.\n");
    fprintf(f, "; Generated by valis2_disasm %s.\n", V2_VERSION_STRING);
    fprintf(f, "; =========================================================================\n\n");
}

bool listing_write(const analysis *a, size_t module_index, const char *path)
{
    const module *m = &a->modules[module_index];
    listing_ctx l = {a, m};
    FILE *f = v2_fs_open(path, "wb");
    uint32_t pc = m->base;

    if (f == NULL) {
        return false;
    }
    print_header(f, m);
    fprintf(f, "; ---- text section\n\n");
    while (pc < m->data_end) {
        const uint16_t at = m->attr[pc - m->base];

        if (pc == m->text_end) {
            fprintf(f, "\n; ---- data section\n\n");
        }
        if ((at & ATTR_INSN) != 0) {
            v2_m68k_insn insn;

            v2_m68k_decode(m->image + (pc - m->base), m->data_end - pc, pc, &insn);
            if ((at & (ATTR_FUNC | ATTR_ENTRY)) != 0) {
                fputc('\n', f);
            }
            print_label(f, m, pc);
            print_instruction(f, &l, module_index, pc, &insn);
            pc += insn.length;
            if (insn.flow == V2_FLOW_RETURN || insn.flow == V2_FLOW_JUMP ||
                insn.flow == V2_FLOW_JUMP_INDIRECT) {
                fputc('\n', f);
            }
            continue;
        }
        {
            const uint32_t limit = (pc < m->text_end) ? m->text_end : m->data_end;
            const uint32_t stop = listing_data_break(m, pc, limit);
            const data_item d =
                listing_data_item(m, pc, stop, (at & (ATTR_POINTER | ATTR_RELOC)) != 0);

            print_label(f, m, pc);
            print_data(f, &l, pc, &d);
            pc += d.length;
        }
    }
    if (m->end > m->data_end) {
        uint32_t start = m->data_end;

        fprintf(f, "\n; ---- bss section (cleared at load time)\n\n");
        for (uint32_t p = m->data_end + 1; p <= m->end; ++p) {
            if (p == m->end || (m->attr[p - m->base] & ATTR_LABEL) != 0) {
                print_label(f, m, start);
                fprintf(f, "  %06X  %-24s %-8s %u\n", (unsigned)start, "", "ds.b",
                        (unsigned)(p - start));
                start = p;
            }
        }
    }
    fprintf(f, "\n; end of %s\n", m->name);
    fclose(f);
    return true;
}

bool listing_write_symbols(const analysis *a, const char *path)
{
    FILE *f = v2_fs_open(path, "wb");

    if (f == NULL) {
        return false;
    }
    fprintf(f, "module\taddress\tlabel\tsection\tkind\tconfidence\treferences\n");
    for (size_t i = 0; i < a->module_count; ++i) {
        const module *m = &a->modules[i];

        if (!m->present) {
            continue;
        }
        for (uint32_t p = m->base; p < m->end; ++p) {
            const uint16_t at = m->attr[p - m->base];
            char label[LABEL_CAPACITY];
            size_t count = 0;

            if (!listing_label(m, p, label, sizeof label)) {
                continue;
            }
            for (size_t j = first_xref(m, p); j < m->xref_count && m->xrefs[j].to == p; ++j) {
                ++count;
            }
            fprintf(f, "%s\t%06X\t%s\t%s\t%s\t%s\t%zu\n", m->name, (unsigned)p, label,
                    p < m->text_end ? "text" : (p < m->data_end ? "data" : "bss"),
                    (at & ATTR_INSN)
                        ? ((at & ATTR_FUNC) ? "routine" : ((at & ATTR_ENTRY) ? "entry" : "code"))
                        : "data",
                    (at & ATTR_INSN) ? confidence_name(attr_confidence(at)) : "", count);
        }
    }
    fclose(f);
    return true;
}
