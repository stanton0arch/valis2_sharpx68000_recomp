/*
 * Coverage: what the execution traces of valis2 say about the static analysis.
 *
 * The emulator records every instruction address it executes, per program,
 * numbered as in the listings. Matched against the analysis, the traces tell
 * which of the instructions found statically really run, which code only
 * running revealed (reached through jumps the analysis could not follow), and
 * which routines no session ever entered. The union of both is the reference
 * code map of the game.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"
#include "base/log.h"
#include "disasm/disasm.h"

#define LOG_TAG "coverage"

enum { MAX_LISTED_RUNS = 64 };

static module *find_module(analysis *a, const char *name)
{
    for (size_t i = 0; i < a->module_count; ++i) {
        if (a->modules[i].present && strcmp(a->modules[i].name, name) == 0) {
            return &a->modules[i];
        }
    }
    return NULL;
}

bool coverage_read(analysis *a, const char *path, coverage_input *input)
{
    FILE *f = v2_fs_open(path, "rb");
    char line[256];

    if (f == NULL) {
        return false;
    }
    ++input->files;
    while (fgets(line, sizeof line, f) != NULL) {
        char *tab = strchr(line, '\t');
        char *end = NULL;
        unsigned long address;
        module *m;

        if (line[0] == '#' || tab == NULL) {
            continue;
        }
        *tab = '\0';
        address = strtoul(tab + 1, &end, 16);
        if (end == tab + 1) {
            continue;
        }
        ++input->lines;
        m = find_module(a, line);
        if (m == NULL) {
            ++input->unknown;
            continue;
        }
        if (address < m->base || address >= m->end || (address & 1u) != 0) {
            ++input->outside;
            continue;
        }
        if (m->executed == NULL) {
            m->executed = calloc(m->end - m->base, 1);
            if (m->executed == NULL) {
                fclose(f);
                return false;
            }
        }
        m->executed[address - m->base] = 1;
    }
    fclose(f);
    return true;
}

static bool executed_at(const module *m, uint32_t address)
{
    return m->executed != NULL && address >= m->base && address < m->end &&
           m->executed[address - m->base] != 0;
}

/* Per-module counts. */
typedef struct module_coverage {
    unsigned found[CONF_LEVELS]; /* instructions of the analysis */
    unsigned ran[CONF_LEVELS];   /* ... seen running */
    unsigned runtime_only;       /* instructions seen running that the analysis did not find */
    unsigned inside;             /* executed addresses in the middle of a known instruction */
    unsigned routines;
    unsigned routines_entered;
} module_coverage;

static module_coverage measure(const module *m)
{
    module_coverage c;

    memset(&c, 0, sizeof c);
    for (uint32_t address = m->base; address < m->end; address += 2) {
        const uint16_t attr = attr_at(m, address);
        const bool ran = executed_at(m, address);

        if (attr & ATTR_INSN) {
            const unsigned level = attr_confidence(attr);

            ++c.found[level];
            c.ran[level] += ran ? 1u : 0u;
            if (attr & ATTR_FUNC) {
                ++c.routines;
                c.routines_entered += ran ? 1u : 0u;
            }
        } else if (ran) {
            if (attr & ATTR_CODE) {
                ++c.inside;
            } else {
                ++c.runtime_only;
            }
        }
    }
    return c;
}

static double percent(unsigned part, unsigned whole)
{
    return whole != 0 ? 100.0 * (double)part / (double)whole : 0.0;
}

static unsigned sum(const unsigned counts[CONF_LEVELS])
{
    unsigned total = 0;

    for (unsigned level = 0; level < CONF_LEVELS; ++level) {
        total += counts[level];
    }
    return total;
}

/* Runs of executed addresses the analysis did not decode, at most MAX_LISTED_RUNS. */
static void write_runtime_runs(FILE *f, const module *m)
{
    unsigned listed = 0;
    uint32_t address = m->base;

    while (address < m->end) {
        uint32_t start;
        unsigned count = 0;

        if (!executed_at(m, address) || (attr_at(m, address) & (ATTR_INSN | ATTR_CODE)) != 0) {
            address += 2;
            continue;
        }
        start = address;
        while (address < m->end && address < start + 0x40 &&
               (executed_at(m, address) || (attr_at(m, address) & (ATTR_INSN | ATTR_CODE)) == 0)) {
            if (executed_at(m, address)) {
                ++count;
            }
            address += 2;
        }
        if (listed++ < MAX_LISTED_RUNS) {
            fprintf(f, "    $%06X-$%06X: %u instruction start%s\n", start, address - 1, count,
                    count == 1 ? "" : "s");
        }
    }
    if (listed > MAX_LISTED_RUNS) {
        fprintf(f, "    (%u more runs)\n", listed - MAX_LISTED_RUNS);
    }
}

/* Routines (call targets) never entered, with their number of instructions up to the next one. */
static void write_routines_never_entered(FILE *f, const module *m)
{
    uint32_t address = m->base;

    while (address < m->text_end) {
        const uint16_t attr = attr_at(m, address);
        char label[LABEL_CAPACITY];
        unsigned instructions = 0;
        unsigned ran = 0;
        uint32_t next;

        if ((attr & (ATTR_INSN | ATTR_FUNC)) != (ATTR_INSN | ATTR_FUNC)) {
            address += 2;
            continue;
        }
        for (next = address; next < m->text_end; next += 2) {
            const uint16_t a = attr_at(m, next);

            if (next != address && (a & (ATTR_INSN | ATTR_FUNC)) == (ATTR_INSN | ATTR_FUNC)) {
                break;
            }
            if (a & ATTR_INSN) {
                ++instructions;
                ran += executed_at(m, next) ? 1u : 0u;
            }
        }
        if (!executed_at(m, address)) {
            if (!listing_label(m, address, label, sizeof label)) {
                snprintf(label, sizeof label, "$%06X", address);
            }
            fprintf(f, "    %-28s $%06X  %4u instructions%s\n", label, address, instructions,
                    ran != 0 ? " (partly reached by other paths)" : "");
        }
        address = next;
    }
}

bool coverage_write_report(const analysis *a, const coverage_input *input, const char *path)
{
    FILE *f = v2_fs_open(path, "wb");
    module_coverage total;
    bool ok;

    if (f == NULL) {
        return false;
    }
    memset(&total, 0, sizeof total);
    fprintf(f,
            "Valis II - coverage of the static analysis by the execution traces\n"
            "\n"
            "Traces read: %u file%s, %u executed addresses (%u of unknown programs, %u outside "
            "their program).\n"
            "Levels of the analysis: proven, table (jump table of guessed size), pointer (code "
            "address found in data).\n"
            "Runtime only: instructions seen running that the analysis did not decode (reached "
            "through jumps it could not follow).\n\n",
            input->files, input->files == 1 ? "" : "s", input->lines, input->unknown,
            input->outside);
    for (size_t i = 0; i < a->module_count; ++i) {
        const module *m = &a->modules[i];
        module_coverage c;

        if (!m->present) {
            continue;
        }
        c = measure(m);
        for (unsigned level = 0; level < CONF_LEVELS; ++level) {
            total.found[level] += c.found[level];
            total.ran[level] += c.ran[level];
        }
        total.runtime_only += c.runtime_only;
        total.inside += c.inside;
        total.routines += c.routines;
        total.routines_entered += c.routines_entered;
        fprintf(f,
                "%-9s %6u of %6u instructions ran (%5.1f %%): proven %u/%u, table %u/%u, pointer "
                "%u/%u; runtime only %u; routines entered %u of %u\n",
                m->name, sum(c.ran), sum(c.found), percent(sum(c.ran), sum(c.found)),
                c.ran[CONF_PROVEN], c.found[CONF_PROVEN], c.ran[CONF_TABLE], c.found[CONF_TABLE],
                c.ran[CONF_POINTER], c.found[CONF_POINTER], c.runtime_only, c.routines_entered,
                c.routines);
        if (c.inside != 0) {
            fprintf(f, "          %u executed addresses fall inside decoded instructions\n",
                    c.inside);
        }
    }
    fprintf(f,
            "%-9s %6u of %6u instructions ran (%5.1f %%); runtime only %u; routines entered %u "
            "of %u\n",
            "total", sum(total.ran), sum(total.found), percent(sum(total.ran), sum(total.found)),
            total.runtime_only, total.routines_entered, total.routines);

    for (size_t i = 0; i < a->module_count; ++i) {
        const module *m = &a->modules[i];
        module_coverage c;

        if (!m->present) {
            continue;
        }
        c = measure(m);
        fprintf(f, "\n=== %s\n", m->name);
        if (c.runtime_only != 0) {
            fprintf(f, "  code revealed by the traces only:\n");
            write_runtime_runs(f, m);
        }
        fprintf(f, "  routines never entered:\n");
        write_routines_never_entered(f, m);
    }
    ok = ferror(f) == 0;
    ok = fclose(f) == 0 && ok;
    return ok;
}

bool coverage_write_map(const analysis *a, const char *path)
{
    static const char *const origin[CONF_LEVELS] = {"proven", "table", "pointer"};
    FILE *f = v2_fs_open(path, "wb");
    bool ok;

    if (f == NULL) {
        return false;
    }
    fprintf(f,
            "# Valis II reference code map: every instruction found by the static analysis or\n"
            "# seen running in an execution trace, addresses numbered as in the listings.\n"
            "# MODULE<TAB>ADDRESS<TAB>ORIGIN (proven, table, pointer or runtime)<TAB>RAN (1/0)\n");
    for (size_t i = 0; i < a->module_count; ++i) {
        const module *m = &a->modules[i];

        if (!m->present) {
            continue;
        }
        for (uint32_t address = m->base; address < m->end; address += 2) {
            const uint16_t attr = attr_at(m, address);
            const bool ran = executed_at(m, address);

            if (attr & ATTR_INSN) {
                fprintf(f, "%s\t%06X\t%s\t%d\n", m->name, address, origin[attr_confidence(attr)],
                        ran ? 1 : 0);
            } else if (ran && (attr & ATTR_CODE) == 0) {
                fprintf(f, "%s\t%06X\truntime\t1\n", m->name, address);
            }
        }
    }
    ok = ferror(f) == 0;
    ok = fclose(f) == 0 && ok;
    return ok;
}
