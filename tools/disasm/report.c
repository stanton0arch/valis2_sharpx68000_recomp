/*
 * Analysis report: what the programs use of the machine and of the system.
 *
 * report.txt is meant to be read; events.tsv lists every event, one per line,
 * for scripts and for the later steps.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "base/compiler.h"
#include "base/fs.h"
#include "disasm/disasm.h"
#include "v2_version.h"
#include "x68k/x68k_names.h"

enum { MAX_VALUES = 12, MAX_SITES = 6, MAX_HW_GROUPS = 512, MAX_LISTED = 400 };

typedef struct site {
    uint8_t module;
    uint32_t pc;
} site;

typedef struct values {
    uint32_t items[MAX_VALUES];
    unsigned count;
    bool overflow;
} values;

static void values_add(values *v, uint32_t value)
{
    for (unsigned i = 0; i < v->count; ++i) {
        if (v->items[i] == value) {
            return;
        }
    }
    if (v->count == MAX_VALUES) {
        v->overflow = true;
        return;
    }
    v->items[v->count++] = value;
}

static int compare_u32(const void *a, const void *b)
{
    const uint32_t x = *(const uint32_t *)a;
    const uint32_t y = *(const uint32_t *)b;

    return x < y ? -1 : (x > y ? 1 : 0);
}

static void values_print(FILE *f, values *v, const char *prefix)
{
    if (v->count == 0) {
        return;
    }
    qsort(v->items, v->count, sizeof v->items[0], compare_u32);
    fputs(prefix, f);
    for (unsigned i = 0; i < v->count; ++i) {
        fprintf(f, "%s$%X", i > 0 ? " " : "", (unsigned)v->items[i]);
    }
    if (v->overflow) {
        fputs(" ...", f);
    }
}

typedef struct usage {
    unsigned count;
    unsigned probable;
    uint32_t modules; /* bit per module */
    site sites[MAX_SITES];
    unsigned site_count;
    values v1;
    values v2;
    char texts[4][EVENT_TEXT_CAPACITY];
    unsigned text_count;
} usage;

static void usage_add(usage *u, const event *e)
{
    ++u->count;
    if (e->confidence != CONF_PROVEN) {
        ++u->probable;
    }
    u->modules |= 1u << e->module;
    if (u->site_count < MAX_SITES) {
        u->sites[u->site_count].module = e->module;
        u->sites[u->site_count].pc = e->pc;
        ++u->site_count;
    }
    if (e->text[0] != '\0') {
        for (unsigned i = 0; i < u->text_count; ++i) {
            if (strcmp(u->texts[i], e->text) == 0) {
                return;
            }
        }
        if (u->text_count < 4) {
            snprintf(u->texts[u->text_count++], sizeof u->texts[0], "%s", e->text);
        }
    }
}

static void print_modules(FILE *f, const analysis *a, uint32_t mask)
{
    bool first = true;

    for (size_t i = 0; i < a->module_count; ++i) {
        if (mask & (1u << i)) {
            fprintf(f, "%s%s", first ? "" : ", ", a->modules[i].name);
            first = false;
        }
    }
}

static void print_sites(FILE *f, const analysis *a, const usage *u)
{
    for (unsigned i = 0; i < u->site_count; ++i) {
        fprintf(f, "%s%s:%06X", i > 0 ? " " : "", a->modules[u->sites[i].module].name,
                (unsigned)u->sites[i].pc);
    }
    if (u->count > u->site_count) {
        fprintf(f, " ...");
    }
}

static void heading(FILE *f, const char *title)
{
    fprintf(f, "\n%s\n", title);
    for (size_t i = 0; title[i] != '\0'; ++i) {
        fputc('-', f);
    }
    fputs("\n\n", f);
}

/* ---------------------------------------------------------------------------------------------
 * Sections
 */

static void section_programs(FILE *f, const analysis *a)
{
    heading(f, "1. Programs");
    fprintf(f, "%-9s %-4s %-11s %-4s %-15s %7s %7s %7s %7s %6s %6s %6s %6s\n", "module", "disk",
            "file", "fmt", "address range", "text", "data", "bss", "code", "proven", "table", "ptr",
            "routs");
    for (size_t i = 0; i < a->module_count; ++i) {
        const module *m = &a->modules[i];
        unsigned code = 0;

        if (!m->present) {
            fprintf(f, "%-9s %-4u %-11s not analysed: %s\n", m->name, m->disk, m->path, m->error);
            continue;
        }
        for (uint32_t p = m->base; p < m->text_end; ++p) {
            if (m->attr[p - m->base] & ATTR_CODE) {
                ++code;
            }
        }
        fprintf(f, "%-9s %-4u %-11s %-4s $%06X-$%06X %7u %7u %7u %6.1f%% %6u %6u %6u %6u\n",
                m->name, m->disk, m->path, v2_exe_format_name(m->exe.format), (unsigned)m->base,
                (unsigned)m->end, (unsigned)m->exe.text_size, (unsigned)m->exe.data_size,
                (unsigned)m->exe.bss_size, m->exe.text_size ? 100.0 * code / m->exe.text_size : 0.0,
                m->insns[CONF_PROVEN], m->insns[CONF_TABLE], m->insns[CONF_POINTER], m->functions);
    }
    fputs("\n'code' is the share of the text section decoded as instructions; the rest of the\n"
          "text holds data (tables, strings, variables) or code no analysed path reaches.\n"
          "Instructions by confidence: 'proven' (direct control flow from an entry point,\n"
          "bounded jump tables, constant registers, installed handlers), 'table' (jump\n"
          "tables whose number of entries was guessed), 'ptr' (code addresses found in data\n"
          "or stored by instructions). 'routs' counts routine entry points.\n"
          ".X programs are placed at $800000 (VBOOT) and $900000 (SND_XDRV) for the analysis.\n",
          f);

    fputs("\nText not decoded as instructions, in runs of consecutive bytes. A run is\n"
          "'code-like' when its first bytes pass the plausibility check (valid instructions\n"
          "ending with a return or a jump): unreached routines, or data that happens to\n"
          "decode. The largest code-like runs are listed for the next step.\n\n",
          f);
    fprintf(f, "%-9s %6s %8s %10s %10s  %s\n", "module", "runs", "bytes", "code-like", "bytes",
            "largest code-like runs");
    for (size_t i = 0; i < a->module_count; ++i) {
        const module *m = &a->modules[i];
        const unsigned listed =
            m->code_like_count < MAX_CODE_LIKE ? m->code_like_count : MAX_CODE_LIKE;

        if (!m->present) {
            continue;
        }
        fprintf(f, "%-9s %6u %8u %10u %10u ", m->name, m->gap_count, m->gap_bytes,
                m->code_like_count, m->code_like_bytes);
        for (unsigned j = 0; j < listed && j < 6; ++j) {
            fprintf(f, " $%06X+%u", (unsigned)m->code_like[j].start,
                    (unsigned)m->code_like[j].size);
        }
        fputc('\n', f);
    }
}

static void section_sequence(FILE *f, const analysis *a, const char *name)
{
    size_t index = a->module_count;
    char title[64];

    for (size_t i = 0; i < a->module_count; ++i) {
        if (strcmp(a->modules[i].name, name) == 0 && a->modules[i].present) {
            index = i;
        }
    }
    if (index == a->module_count) {
        return;
    }
    snprintf(title, sizeof title, "2. System calls of %s, in address order", name);
    heading(f, title);
    for (size_t i = 0; i < a->event_count; ++i) {
        const event *e = &a->events[i];

        if (e->module != index) {
            continue;
        }
        switch ((event_kind)e->kind) {
        case EV_IOCS: {
            const char *n = e->number >= 0 ? v2_iocs_name((unsigned)e->number) : NULL;

            fprintf(f, "  %06X  IOCS %-12s", (unsigned)e->pc, n != NULL ? n : "?");
            if (e->args_known & 1u) {
                fprintf(f, " d1=$%X", (unsigned)e->args[0]);
            }
            if (e->args_known & 2u) {
                fprintf(f, " d2=$%X", (unsigned)e->args[1]);
            }
            if (e->args_known & 8u) {
                fprintf(f, " a1=$%X", (unsigned)e->args[3]);
            }
            fputc('\n', f);
            break;
        }
        case EV_DOS: {
            const char *n = v2_dos_name((unsigned)e->number);

            fprintf(f, "  %06X  DOS  %-12s %s%s%s\n", (unsigned)e->pc, n != NULL ? n : "?",
                    e->text[0] ? "\"" : "", e->text, e->text[0] ? "\"" : "");
            break;
        }
        case EV_VECTOR:
            fprintf(f, "  %06X  sets %s", (unsigned)e->pc, e->text);
            if (e->value_known) {
                fprintf(f, " to $%06X", (unsigned)e->value);
            }
            fputc('\n', f);
            break;
        case EV_EXTERNAL:
            if (e->access == V2_ACC_NONE && strncmp(e->text, "call", 4) == 0) {
                fprintf(f, "  %06X  %s ($%06X)\n", (unsigned)e->pc, e->text, (unsigned)e->address);
            }
            break;
        default:
            break;
        }
    }
}

static void section_iocs(FILE *f, const analysis *a)
{
    usage *u = calloc(257, sizeof *u);
    unsigned used = 0;

    if (u == NULL) {
        return;
    }
    for (size_t i = 0; i < a->event_count; ++i) {
        const event *e = &a->events[i];

        if (e->kind == EV_IOCS) {
            usage *x = &u[e->number >= 0 ? (unsigned)e->number : 256u];

            usage_add(x, e);
            if (e->args_known & 1u) {
                values_add(&x->v1, e->args[0]);
            }
        }
    }
    heading(f, "3. IOCS calls (TRAP #15)");
    fprintf(f, "Function number from D0 just before the TRAP. 'doc' marks the calls described in\n"
               "docs/x68000-dev-guide; the other names follow the standard IOCS equate list.\n"
               "'d1' lists the D1 values seen (mode, port, vector...), when known.\n\n");
    for (unsigned n = 0; n < 256; ++n) {
        const char *name = v2_iocs_name(n);

        if (u[n].count == 0) {
            continue;
        }
        ++used;
        fprintf(f, "  $%02X %-12s %-3s %4u site%s", n, name != NULL ? name : "(unnamed)",
                v2_iocs_documented(n) ? "doc" : "", u[n].count, u[n].count == 1 ? " " : "s");
        if (u[n].probable) {
            fprintf(f, " (%u not proven)", u[n].probable);
        }
        fputs("  in ", f);
        print_modules(f, a, u[n].modules);
        values_print(f, &u[n].v1, "; d1: ");
        fputs("\n       at ", f);
        print_sites(f, a, &u[n]);
        fputc('\n', f);
    }
    fprintf(f, "\n%u distinct IOCS calls.\n", used);
    if (u[256].count > 0) {
        fprintf(f, "%u call site%s where D0 is not known statically: ", u[256].count,
                u[256].count == 1 ? "" : "s");
        print_sites(f, a, &u[256]);
        fputc('\n', f);
    } else {
        fputs("Every IOCS call number is known statically.\n", f);
    }
    free(u);
}

static void section_dos(FILE *f, const analysis *a)
{
    usage *u = calloc(256, sizeof *u);
    unsigned used = 0;

    if (u == NULL) {
        return;
    }
    for (size_t i = 0; i < a->event_count; ++i) {
        const event *e = &a->events[i];

        if (e->kind == EV_DOS) {
            usage_add(&u[e->number & 0xFF], e);
        }
    }
    heading(f, "4. DOS calls (Human68k, $FFxx)");
    for (unsigned n = 0; n < 256; ++n) {
        const char *name = v2_dos_name(n);

        if (u[n].count == 0) {
            continue;
        }
        ++used;
        fprintf(f, "  $FF%02X %-10s %4u site%s  in ", n, name != NULL ? name : "(reserved)",
                u[n].count, u[n].count == 1 ? " " : "s");
        print_modules(f, a, u[n].modules);
        for (unsigned i = 0; i < u[n].text_count; ++i) {
            fprintf(f, "%s\"%s\"", i == 0 ? "; " : " ", u[n].texts[i]);
        }
        fputs("\n       at ", f);
        print_sites(f, a, &u[n]);
        fputc('\n', f);
    }
    fprintf(f, "\n%u distinct DOS calls.\n", used);
    free(u);
}

static void section_traps(FILE *f, const analysis *a)
{
    usage u[16];
    bool any = false;

    memset(u, 0, sizeof u);
    for (size_t i = 0; i < a->event_count; ++i) {
        const event *e = &a->events[i];

        if (e->kind == EV_TRAP && e->number >= 0 && e->number < 15) {
            usage_add(&u[e->number], e);
            if (e->args_known & 1u) {
                values_add(&u[e->number].v1, e->args[0] & 0xFFFF);
            }
        }
    }
    heading(f, "5. Other traps (TRAP #0 to #14)");
    fprintf(f, "Services installed by the programs themselves (see section 6 for the handlers).\n"
               "'d0' lists the D0 values seen at the call sites (low word).\n\n");
    for (unsigned n = 0; n < 15; ++n) {
        if (u[n].count == 0) {
            continue;
        }
        any = true;
        fprintf(f, "  TRAP #%-2u %5u site%s  in ", n, u[n].count, u[n].count == 1 ? " " : "s");
        print_modules(f, a, u[n].modules);
        values_print(f, &u[n].v1, "; d0: ");
        fputs("\n       at ", f);
        print_sites(f, a, &u[n]);
        fputc('\n', f);
    }
    if (!any) {
        fputs("  none\n", f);
    }
}

static void section_vectors(FILE *f, const analysis *a)
{
    unsigned count = 0;

    heading(f, "6. Exception vectors and handlers set by the programs");
    for (size_t i = 0; i < a->event_count; ++i) {
        const event *e = &a->events[i];

        if (e->kind != EV_VECTOR) {
            continue;
        }
        ++count;
        fprintf(f, "  %-8s %06X%c  %s", a->modules[e->module].name, (unsigned)e->pc,
                confidence_mark(e->confidence), e->text);
        if (e->number >= 0 && strncmp(e->text, "vector", 6) != 0 &&
            strncmp(e->text, "IOCS table", 10) != 0) {
            const char *name = v2_vector_name((unsigned)e->number);

            fprintf(f, " (vector $%02X%s%s)", (unsigned)e->number, name ? " " : "",
                    name ? name : "");
        }
        if (e->value_known) {
            fprintf(f, " -> $%06X", (unsigned)e->value);
        } else {
            fprintf(f, " -> value not known statically");
        }
        fputc('\n', f);
    }
    if (count == 0) {
        fputs("  none\n", f);
    }
}

typedef struct hw_group {
    const v2_io_register *reg;
    const v2_io_area *area;
    uint32_t low;
    uint32_t high;
    unsigned reads;
    unsigned writes;
    unsigned addresses; /* address taken without access (LEA, PEA) */
    unsigned sizes;     /* bit per size */
    uint32_t modules;
    values written;
    site first;
} hw_group;

static int compare_groups(const void *x, const void *y)
{
    const hw_group *a = x;
    const hw_group *b = y;

    return a->low < b->low ? -1 : (a->low > b->low ? 1 : 0);
}

static void section_hardware(FILE *f, const analysis *a)
{
    hw_group *groups = calloc(MAX_HW_GROUPS, sizeof *groups);
    size_t count = 0;
    const char *device = "";

    if (groups == NULL) {
        return;
    }
    for (size_t i = 0; i < a->event_count; ++i) {
        const event *e = &a->events[i];
        const v2_io_register *reg;
        const v2_io_area *area;
        hw_group *g = NULL;

        if (e->kind != EV_HARDWARE) {
            continue;
        }
        reg = v2_io_register_at(e->address);
        area = v2_io_area_of(e->address);
        for (size_t j = 0; j < count; ++j) {
            if (groups[j].reg == reg && (reg != NULL || groups[j].area == area)) {
                g = &groups[j];
                break;
            }
        }
        if (g == NULL) {
            if (count == MAX_HW_GROUPS) {
                continue;
            }
            g = &groups[count++];
            g->reg = reg;
            g->area = area;
            g->low = e->address;
            g->high = e->address;
            g->first.module = e->module;
            g->first.pc = e->pc;
        }
        if (e->address < g->low) {
            g->low = e->address;
        }
        if (e->address > g->high) {
            g->high = e->address;
        }
        if (e->access == V2_ACC_NONE) {
            ++g->addresses;
        }
        if (e->access & V2_ACC_READ) {
            ++g->reads;
        }
        if (e->access & V2_ACC_WRITE) {
            ++g->writes;
            if (e->value_known) {
                values_add(&g->written, e->value);
            }
        }
        g->sizes |= 1u << e->size;
        g->modules |= 1u << e->module;
    }
    qsort(groups, count, sizeof groups[0], compare_groups);

    heading(f, "7. Hardware registers and system memory accessed");
    fprintf(f, "Accesses with a statically known address: absolute addresses, and address\n"
               "registers loaded with a constant just before. R = reads, W = writes (a\n"
               "read-modify-write counts as both), A = address taken (LEA/PEA), sizes in bytes.\n"
               "'<-' lists immediate values written.\n");
    for (size_t i = 0; i < count; ++i) {
        hw_group *g = &groups[i];
        char where[160];

        if (strcmp(g->area->device, device) != 0) {
            device = g->area->device;
            fprintf(f, "\n  %s: %s ($%06X-$%06X)\n", g->area->device, g->area->description,
                    (unsigned)g->area->start, (unsigned)g->area->end);
        }
        if (g->reg != NULL) {
            snprintf(where, sizeof where, "%-10s $%06X %s", g->reg->name, (unsigned)g->reg->address,
                     g->reg->description);
        } else if (g->low == g->high) {
            char what[96];

            v2_io_describe(g->low, what, sizeof what);
            snprintf(where, sizeof where, "$%06X %s", (unsigned)g->low, what);
        } else {
            snprintf(where, sizeof where, "$%06X-$%06X", (unsigned)g->low, (unsigned)g->high);
        }
        fprintf(f, "    %-58s R%-4u W%-4u A%-3u size", where, g->reads, g->writes, g->addresses);
        for (unsigned s = 1; s <= 4; s <<= 1) {
            if (g->sizes & (1u << s)) {
                fprintf(f, " %u", s);
            }
        }
        fputs("  ", f);
        print_modules(f, a, g->modules);
        values_print(f, &g->written, " <- ");
        fputc('\n', f);
    }
    if (count == 0) {
        fputs("  none\n", f);
    }
    free(groups);
}

static void section_external(FILE *f, const analysis *a)
{
    unsigned listed = 0;
    unsigned data = 0;

    heading(f, "8. References that leave their program");
    fputs("Control flow out of a program:\n", f);
    for (size_t i = 0; i < a->event_count; ++i) {
        const event *e = &a->events[i];

        if (e->kind == EV_EXTERNAL && e->access == V2_ACC_NONE && e->size == 0) {
            fprintf(f, "  %-8s %06X%c  %s ($%06X)\n", a->modules[e->module].name, (unsigned)e->pc,
                    confidence_mark(e->confidence), e->text, (unsigned)e->address);
            ++listed;
        } else if (e->kind == EV_EXTERNAL) {
            ++data;
        }
    }
    if (listed == 0) {
        fputs("  none\n", f);
    }
    fprintf(f, "\nData accesses to main RAM outside the accessing program: %u. By target:\n", data);
    {
        typedef struct target {
            char text[EVENT_TEXT_CAPACITY];
            uint8_t module;
            uint32_t low;
            uint32_t high;
            unsigned count;
        } target;
        target *targets = calloc(256, sizeof *targets);
        size_t count = 0;

        if (targets == NULL) {
            return;
        }
        for (size_t i = 0; i < a->event_count; ++i) {
            const event *e = &a->events[i];
            target *t = NULL;

            if (e->kind != EV_EXTERNAL || (e->access == V2_ACC_NONE && e->size == 0)) {
                continue;
            }
            for (size_t j = 0; j < count; ++j) {
                if (targets[j].module == e->module && strcmp(targets[j].text, e->text) == 0) {
                    t = &targets[j];
                }
            }
            if (t == NULL) {
                if (count == 256) {
                    continue;
                }
                t = &targets[count++];
                t->module = e->module;
                snprintf(t->text, sizeof t->text, "%s", e->text);
                t->low = e->address;
                t->high = e->address;
            }
            if (e->address < t->low) {
                t->low = e->address;
            }
            if (e->address > t->high) {
                t->high = e->address;
            }
            ++t->count;
        }
        for (size_t j = 0; j < count; ++j) {
            fprintf(f, "  %-8s -> %-40s %5u access%s, $%06X-$%06X\n",
                    a->modules[targets[j].module].name, targets[j].text, targets[j].count,
                    targets[j].count == 1 ? "  " : "es", (unsigned)targets[j].low,
                    (unsigned)targets[j].high);
        }
        free(targets);
    }
}

static void section_list(FILE *f, const analysis *a, event_kind kind, const char *title,
                         const char *none)
{
    unsigned count = 0;

    heading(f, title);
    for (size_t i = 0; i < a->event_count; ++i) {
        const event *e = &a->events[i];

        if (e->kind != kind) {
            continue;
        }
        if (++count > MAX_LISTED) {
            continue;
        }
        fprintf(f, "  %-8s %06X%c  ", a->modules[e->module].name, (unsigned)e->pc,
                confidence_mark(e->confidence));
        switch (kind) {
        case EV_TABLE:
            fprintf(f, "%s at $%06X\n", e->text, (unsigned)e->address);
            break;
        case EV_INVALID:
            fprintf(f, "opcode $%04X\n", (unsigned)e->number & 0xFFFF);
            break;
        case EV_CONFLICT:
            fputs("flow reaches the middle of an instruction\n", f);
            break;
        default:
            fprintf(f, "%s\n", e->text);
            break;
        }
    }
    if (count > MAX_LISTED) {
        fprintf(f, "  ... %u more\n", count - MAX_LISTED);
    }
    if (count == 0) {
        fprintf(f, "  %s\n", none);
    } else {
        fprintf(f, "  (%u)\n", count);
    }
}

static void section_privileged(FILE *f, const analysis *a)
{
    heading(f, "13. Supervisor-only instructions");
    for (size_t m = 0; m < a->module_count; ++m) {
        unsigned counts[V2_OP_COUNT] = {0};
        unsigned to_sr = 0;
        unsigned total = 0;

        for (size_t i = 0; i < a->event_count; ++i) {
            const event *e = &a->events[i];

            if (e->kind == EV_PRIVILEGED && e->module == m) {
                ++total;
                if (e->mnemonic == V2_OP_MOVE && strstr(e->text, ",sr") != NULL) {
                    ++to_sr;
                } else {
                    ++counts[e->mnemonic];
                }
            }
        }
        if (total == 0) {
            continue;
        }
        fprintf(f, "  %-8s %4u:", a->modules[m].name, total);
        if (to_sr) {
            fprintf(f, " move to sr %u", to_sr);
        }
        for (unsigned op = 0; op < V2_OP_COUNT; ++op) {
            if (counts[op] > 0) {
                v2_m68k_insn fake;
                char name[16];

                memset(&fake, 0, sizeof fake);
                fake.mnemonic = (uint8_t)op;
                v2_m68k_format_mnemonic(&fake, name, sizeof name);
                fprintf(f, "%s %s %u", to_sr ? "," : "", name, counts[op]);
                to_sr = 1;
            }
        }
        fputc('\n', f);
    }
    fputs("\nThe code that runs these instructions must be in supervisor mode, entered with\n"
          "IOCS _B_SUPER or DOS _SUPER (sections 3 and 4) or through an exception handler.\n",
          f);
}

static void section_anomalies(FILE *f, const analysis *a)
{
    heading(f, "15. Encodings an assembler would not reproduce");
    for (size_t m = 0; m < a->module_count; ++m) {
        unsigned count = 0;
        uint32_t first = 0;

        for (size_t i = 0; i < a->event_count; ++i) {
            const event *e = &a->events[i];

            if (e->kind == EV_NONCANONICAL && e->module == m) {
                if (count++ == 0) {
                    first = e->pc;
                }
            }
        }
        if (count > 0) {
            fprintf(f, "  %-8s %u instruction%s with bits the 68000 ignores, first at $%06X\n",
                    a->modules[m].name, count, count == 1 ? "" : "s", (unsigned)first);
        }
    }
    fputs("\nThese decode normally; the assembler sources of the next step must write them\n"
          "as data words to reproduce the binaries exactly.\n",
          f);
}

/* Values written to CRTC R20 and passed to _CRTMOD: the screen modes the game sets. */
static void section_display(FILE *f, const analysis *a)
{
    heading(f, "16. Display modes set by the programs");
    for (size_t i = 0; i < a->event_count; ++i) {
        const event *e = &a->events[i];

        if (e->kind == EV_HARDWARE && (e->access & V2_ACC_WRITE) && e->value_known &&
            e->address >= 0xE80000 && e->address <= 0xE8002F) {
            const v2_io_register *r = v2_io_register_at(e->address);

            if (r != NULL && (r->address <= 0xE8000E || r->address == 0xE80028)) {
                fprintf(f, "  %-8s %06X  %-8s <- $%04X\n", a->modules[e->module].name,
                        (unsigned)e->pc, r->name, (unsigned)e->value & 0xFFFF);
            }
        } else if (e->kind == EV_HARDWARE && (e->access & V2_ACC_WRITE) && e->value_known &&
                   (e->address == 0xE82400 || e->address == 0xEB0810)) {
            const v2_io_register *r = v2_io_register_at(e->address);

            fprintf(f, "  %-8s %06X  %-8s <- $%04X\n", a->modules[e->module].name, (unsigned)e->pc,
                    r != NULL ? r->name : "?", (unsigned)e->value & 0xFFFF);
        } else if (e->kind == EV_IOCS && e->number == 0x10) {
            fprintf(f, "  %-8s %06X  _CRTMOD  d1 = %s", a->modules[e->module].name, (unsigned)e->pc,
                    (e->args_known & 1u) ? "" : "not known");
            if (e->args_known & 1u) {
                fprintf(f, "$%X", (unsigned)e->args[0]);
            }
            fputc('\n', f);
        }
    }
    fputs("\nCRTC R20 bits: 1-0 horizontal size (0 256, 1 512, 2 768), 3-2 vertical size\n"
          "(0 256, 1 512), 4 31 kHz, 9-8 colors (0 16, 1 256, 3 65536). Values written\n"
          "through a register loaded elsewhere do not appear here.\n",
          f);
}

static void section_scope(FILE *f, const analysis *a)
{
    bool iocs[256] = {false};
    bool dos[256] = {false};
    const char *devices[64];
    size_t device_count = 0;

    heading(f, "17. Scope for the next steps");
    for (size_t i = 0; i < a->event_count; ++i) {
        const event *e = &a->events[i];

        if (e->kind == EV_IOCS && e->number >= 0) {
            iocs[e->number] = true;
        } else if (e->kind == EV_DOS) {
            dos[e->number & 0xFF] = true;
        } else if (e->kind == EV_HARDWARE && v2_io_is_hardware(e->address)) {
            const char *d = v2_io_area_of(e->address)->device;
            bool seen = false;

            for (size_t j = 0; j < device_count; ++j) {
                seen = seen || strcmp(devices[j], d) == 0;
            }
            if (!seen && device_count < V2_ARRAY_COUNT(devices)) {
                devices[device_count++] = d;
            }
        }
    }
    fputs("IOCS calls to reimplement:", f);
    for (unsigned n = 0; n < 256; ++n) {
        if (iocs[n]) {
            const char *name = v2_iocs_name(n);

            if (name != NULL) {
                fprintf(f, " %s", name);
            } else {
                fprintf(f, " $%02X", n);
            }
        }
    }
    fputs("\nDOS calls to reimplement:", f);
    for (unsigned n = 0; n < 256; ++n) {
        if (dos[n]) {
            const char *name = v2_dos_name(n);

            fprintf(f, " %s", name != NULL ? name : "?");
        }
    }
    fputs("\nDevices accessed directly:", f);
    for (size_t j = 0; j < device_count; ++j) {
        fprintf(f, " %s", devices[j]);
    }
    fputs("\n\nThe lists only cover the code the analysis reached; the interpreter of step 4\n"
          "logs any other call or register as it runs.\n",
          f);
}

bool report_write(const analysis *a, const v2_disk_set *set, const char *path)
{
    FILE *f = v2_fs_open(path, "wb");
    const time_t now = time(NULL);
    char date[32] = "";

    if (f == NULL) {
        return false;
    }
    strftime(date, sizeof date, "%Y-%m-%d %H:%M:%S", localtime(&now));
    fprintf(f, "Valis II (Sharp X68000): static analysis of the programs\n");
    fprintf(f, "Generated by valis2_disasm %s on %s.\n", V2_VERSION_STRING, date);
    fprintf(f, "Disks:");
    for (size_t i = 0; i < set->count; ++i) {
        fprintf(f, " %u=%s", set->disks[i].number, v2_path_file_name(set->disks[i].path));
    }
    fprintf(f,
            "\nHeuristic rounds: %u (pointer scan). After an address, '~' marks code reached\n"
            "through a jump table of guessed size, '?' code reached through a code pointer\n"
            "found in data; no mark means proven (see section 1).\n",
            a->rounds);

    section_programs(f, a);
    section_sequence(f, a, "VBOOT");
    section_iocs(f, a);
    section_dos(f, a);
    section_traps(f, a);
    section_vectors(f, a);
    section_hardware(f, a);
    section_external(f, a);
    section_list(f, a, EV_TABLE, "9. Jump tables resolved", "none");
    section_list(f, a, EV_INDIRECT, "10. Indirect jumps and calls left unresolved", "none");
    section_list(f, a, EV_SELF_WRITE, "11. Writes into decoded instructions (self-modifying code)",
                 "none found");
    section_list(f, a, EV_INVALID, "12. Control flows that reach invalid instructions", "none");
    section_privileged(f, a);
    section_list(f, a, EV_CONFLICT, "14. Control flows into the middle of an instruction", "none");
    section_anomalies(f, a);
    section_display(f, a);
    section_scope(f, a);
    fclose(f);
    return true;
}

bool report_write_events(const analysis *a, const char *path)
{
    FILE *f = v2_fs_open(path, "wb");

    if (f == NULL) {
        return false;
    }
    fprintf(f, "module\tpc\tkind\tconfidence\tnumber\tname\taddress\tdetail\taccess\tsize\tvalue\t"
               "arg1\targ2\targ3\targ4\ttext\n");
    for (size_t i = 0; i < a->event_count; ++i) {
        const event *e = &a->events[i];
        const char *name = "";
        char detail[160] = "";

        if (e->kind == EV_IOCS && e->number >= 0) {
            name = v2_iocs_name((unsigned)e->number);
        } else if (e->kind == EV_DOS) {
            name = v2_dos_name((unsigned)e->number);
        } else if (e->kind == EV_HARDWARE) {
            v2_io_describe(e->address, detail, sizeof detail);
        }
        fprintf(f, "%s\t%06X\t%s\t%s\t%d\t%s\t%06X\t%s\t%s\t%u\t", a->modules[e->module].name,
                (unsigned)e->pc, event_kind_name((event_kind)e->kind),
                confidence_name(e->confidence), (int)e->number, name != NULL ? name : "",
                (unsigned)e->address, detail,
                e->access == V2_ACC_RW
                    ? "rw"
                    : (e->access == V2_ACC_WRITE ? "w" : (e->access == V2_ACC_READ ? "r" : "")),
                (unsigned)e->size);
        if (e->value_known) {
            fprintf(f, "%X", (unsigned)e->value);
        }
        for (unsigned j = 0; j < EVENT_ARGS; ++j) {
            fputc('\t', f);
            if (e->args_known & (1u << j)) {
                fprintf(f, "%X", (unsigned)e->args[j]);
            }
        }
        fprintf(f, "\t%s\n", e->text);
    }
    fclose(f);
    return true;
}
