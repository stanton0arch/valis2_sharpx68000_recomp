/*
 * A program's instructions: functions, tables and output files.
 */
#include <stdlib.h>
#include <string.h>

#include "base/log.h"
#include "recomp/recomp.h"

#define LOG_TAG "recomp"
#define NO_OWNER SIZE_MAX

bool rc_add_insn(rc_module *m, uint32_t pc, const v2_m68k_insn *insn)
{
    rc_insn *ri;

    if (m->insn_count == m->insn_capacity) {
        const size_t capacity = m->insn_capacity != 0 ? m->insn_capacity * 2 : 1024;
        rc_insn *grown = realloc(m->insns, capacity * sizeof *grown);

        if (grown == NULL) {
            return false;
        }
        m->insns = grown;
        m->insn_capacity = capacity;
    }
    ri = &m->insns[m->insn_count++];
    memset(ri, 0, sizeof *ri);
    ri->pc = pc;
    ri->insn = *insn;
    ri->function = RC_NO_FUNCTION;
    return true;
}

static int compare_insns(const void *a, const void *b)
{
    const rc_insn *x = a;
    const rc_insn *y = b;

    return x->pc < y->pc ? -1 : (x->pc > y->pc ? 1 : 0);
}

static uint32_t span_start(const rc_module *m)
{
    return m->link_base - m->prologue;
}

const rc_insn *rc_insn_at(const rc_module *m, uint32_t pc)
{
    const uint32_t offset = pc - span_start(m);
    long i;

    if ((pc & 1u) != 0 || offset >= m->span || m->index == NULL) {
        return NULL;
    }
    i = m->index[offset >> 1];
    return i >= 0 ? &m->insns[i] : NULL;
}

bool rc_is_volatile(const rc_module *m, uint32_t pc)
{
    for (size_t i = 0; i < m->volatile_count; ++i) {
        if (pc >= m->volatiles[i].start && pc < m->volatiles[i].end) {
            return true;
        }
    }
    return false;
}

unsigned rc_reloc_at(const rc_module *m, uint32_t pc)
{
    if (m->relocs == NULL || pc < m->link_base || pc - m->link_base >= m->text_size) {
        return 0;
    }
    return m->relocs[pc - m->link_base];
}

/* Listing addresses where execution goes on after ri without a call or a return. */
static size_t successors(const rc_insn *ri, uint32_t out[2])
{
    const v2_m68k_insn *in = &ri->insn;
    const uint32_t next = ri->pc + in->length;
    size_t n = 0;

    switch (in->flow) {
    case V2_FLOW_NEXT:
    case V2_FLOW_CALL:
    case V2_FLOW_CALL_INDIRECT:
    case V2_FLOW_TRAP:
    case V2_FLOW_LINE_F:
        out[n++] = next;
        break;
    case V2_FLOW_JUMP:
        if (in->has_target) {
            out[n++] = in->target;
        }
        break;
    case V2_FLOW_BRANCH:
        out[n++] = in->target;
        out[n++] = next;
        break;
    default:
        break;
    }
    return n;
}

static bool translated(const rc_insn *ri)
{
    return ri != NULL && !ri->interpreted;
}

/* Splits the translated instructions into functions (see recomp.h). */
static bool partition(rc_module *m, bool *is_entry)
{
    const size_t n = m->insn_count;
    size_t *owner = malloc((n ? n : 1) * sizeof *owner);
    size_t *stack = malloc((n ? n : 1) * sizeof *stack);
    bool ok = owner != NULL && stack != NULL;

    while (ok) {
        bool conflicts = false;
        size_t unowned = n;

        for (size_t i = 0; i < n; ++i) {
            owner[i] = is_entry[i] ? i : NO_OWNER;
        }
        for (size_t e = 0; e < n; ++e) {
            size_t depth = 0;

            if (!is_entry[e]) {
                continue;
            }
            stack[depth++] = e;
            while (depth > 0) {
                const size_t x = stack[--depth];
                uint32_t next[2];
                const size_t count = successors(&m->insns[x], next);

                for (size_t k = 0; k < count; ++k) {
                    const rc_insn *s = rc_insn_at(m, next[k]);
                    size_t si;

                    if (!translated(s)) {
                        continue;
                    }
                    si = (size_t)(s - m->insns);
                    if (is_entry[si]) {
                        continue;
                    }
                    if (owner[si] == NO_OWNER) {
                        owner[si] = e;
                        stack[depth++] = si;
                    } else if (owner[si] != e) {
                        is_entry[si] = true; /* reached from two entries: a function of its own */
                        conflicts = true;
                    }
                }
            }
        }
        if (conflicts) {
            continue;
        }
        for (size_t i = 0; i < n; ++i) {
            if (!m->insns[i].interpreted && owner[i] == NO_OWNER) {
                unowned = i;
                break;
            }
        }
        if (unowned == n) {
            break;
        }
        is_entry[unowned] = true; /* code no entry reaches (a loop entered from outside) */
    }
    if (ok) {
        size_t count = 0;

        for (size_t i = 0; i < n; ++i) {
            count += is_entry[i] ? 1u : 0u;
        }
        m->functions = calloc(count ? count : 1, sizeof *m->functions);
        ok = m->functions != NULL;
        for (size_t i = 0; ok && i < n; ++i) {
            if (is_entry[i]) {
                rc_function *f = &m->functions[m->function_count];

                f->entry = m->insns[i].pc;
                m->insns[i].function = (uint32_t)m->function_count;
                ++m->function_count;
            }
        }
        for (size_t i = 0; ok && i < n; ++i) {
            if (!is_entry[i] && owner[i] != NO_OWNER) {
                m->insns[i].function = m->insns[owner[i]].function;
            }
        }
        for (size_t i = 0; ok && i < n; ++i) {
            if (m->insns[i].function != RC_NO_FUNCTION) {
                ++m->functions[m->insns[i].function].count;
            }
        }
        for (size_t f = 0; ok && f < m->function_count; ++f) {
            m->functions[f].members = malloc(m->functions[f].count * sizeof(size_t));
            ok = m->functions[f].members != NULL;
            m->functions[f].count = 0;
        }
        for (size_t i = 0; ok && i < n; ++i) {
            const uint32_t fi = m->insns[i].function;

            if (fi != RC_NO_FUNCTION) {
                rc_function *f = &m->functions[fi];

                if (f->count == 0) {
                    f->low = m->insns[i].pc;
                }
                f->members[f->count++] = i;
            }
        }
    }
    free(owner);
    free(stack);
    return ok;
}

bool rc_finish(rc_module *m, const uint32_t *entries, size_t entry_count,
               const uint32_t *watched, size_t watched_count)
{
    size_t kept = 0;
    bool *is_entry;
    bool *reached;
    bool ok;

    qsort(m->insns, m->insn_count, sizeof *m->insns, compare_insns);
    /* Keep the first of overlapping instructions. */
    for (size_t i = 0; i < m->insn_count; ++i) {
        if (kept > 0 && m->insns[i].pc < m->insns[kept - 1].pc + m->insns[kept - 1].insn.length) {
            V2_LOGW(LOG_TAG, "%s: instruction at $%06X overlaps the one at $%06X, dropped", m->name,
                    (unsigned)m->insns[i].pc, (unsigned)m->insns[kept - 1].pc);
            continue;
        }
        m->insns[kept++] = m->insns[i];
    }
    m->insn_count = kept;
    m->index = malloc((m->span / 2 + 1) * sizeof *m->index);
    is_entry = calloc(m->insn_count ? m->insn_count : 1, sizeof *is_entry);
    reached = calloc(m->insn_count ? m->insn_count : 1, sizeof *reached);
    if (m->index == NULL || is_entry == NULL || reached == NULL) {
        free(is_entry);
        free(reached);
        return false;
    }
    for (size_t w = 0; w <= m->span / 2; ++w) {
        m->index[w] = -1;
    }
    for (size_t i = 0; i < m->insn_count; ++i) {
        const uint32_t offset = m->insns[i].pc - span_start(m);

        if (offset < m->span) {
            m->index[offset >> 1] = (long)i;
        }
    }
    for (size_t i = 0; i < m->insn_count; ++i) {
        const char *why = rc_untranslatable(m, &m->insns[i]);

        if (why != NULL) {
            m->insns[i].interpreted = true;
            V2_LOGW(LOG_TAG, "%s: the instruction at $%06X is left to the interpreter: %s",
                    m->name, (unsigned)m->insns[i].pc, why);
        }
    }
    for (size_t i = 0; i < watched_count; ++i) {
        const rc_insn *ri = rc_insn_at(m, watched[i]);

        if (ri != NULL) {
            m->insns[ri - m->insns].watch = true;
        }
    }
    for (size_t i = 0; i < entry_count; ++i) {
        const rc_insn *ri = rc_insn_at(m, entries[i]);

        if (translated(ri)) {
            is_entry[ri - m->insns] = true;
        }
    }
    /* Instructions no other one leads to are entered from outside. */
    for (size_t i = 0; i < m->insn_count; ++i) {
        uint32_t next[2];
        const size_t count = successors(&m->insns[i], next);

        if (m->insns[i].interpreted) {
            continue;
        }
        for (size_t k = 0; k < count; ++k) {
            const rc_insn *s = rc_insn_at(m, next[k]);

            if (translated(s)) {
                reached[s - m->insns] = true;
            }
        }
    }
    for (size_t i = 0; i < m->insn_count; ++i) {
        if (!m->insns[i].interpreted && !reached[i]) {
            is_entry[i] = true;
        }
    }
    ok = partition(m, is_entry);
    free(is_entry);
    free(reached);
    return ok;
}

void rc_free(rc_module *m)
{
    for (size_t f = 0; f < m->function_count; ++f) {
        free(m->functions[f].members);
    }
    free(m->functions);
    free(m->insns);
    free(m->index);
    memset(m, 0, sizeof *m);
}

/* ---------------------------------------------------------------------------------------------
 * Output
 */

static size_t smallest_chunk(const rc_output *out)
{
    size_t best = 0;

    for (size_t i = 1; i < out->chunk_count; ++i) {
        if (out->chunk_size[i] < out->chunk_size[best]) {
            best = i;
        }
    }
    return best;
}

void rc_write_module(const rc_module *m, rc_output *out)
{
    const uint32_t start = span_start(m);
    char name[48];
    char base[48];
    size_t translated_count = 0;

    rc_base(m, base, sizeof base);
    fprintf(out->header, "\n/* %s: %zu functions */\n", m->name, m->function_count);
    if (m->relocatable) {
        fprintf(out->header, "extern uint32_t v2n_base_%s;\n", m->name);
    }
    fprintf(out->header, "extern v2_native_rewrite *v2n_rewrites_%s[%zu];\n", m->name,
            m->function_count);
    for (size_t f = 0; f < m->function_count; ++f) {
        rc_function_name(m, f, name, sizeof name);
        fprintf(out->header, "void %s(v2_m68k_cpu *c);\n", name);
    }
    for (size_t f = 0; f < m->function_count; ++f) {
        const size_t chunk = smallest_chunk(out);

        rc_emit_function(out->chunks[chunk], m, f);
        out->chunk_size[chunk] += m->functions[f].count;
        translated_count += m->functions[f].count;
    }

    if (m->relocatable) {
        fprintf(out->tables, "\nuint32_t v2n_base_%s;\n", m->name);
    }
    fprintf(out->tables, "\nstatic const v2_native_fn v2n_functions_%s[%zu] = {", m->name,
            m->function_count);
    for (size_t f = 0; f < m->function_count; ++f) {
        rc_function_name(m, f, name, sizeof name);
        fprintf(out->tables, "%s%s,", f % 4 == 0 ? "\n    " : " ", name);
    }
    fprintf(out->tables, "\n};\n");
    fprintf(out->tables, "\nstatic const v2_native_entry v2n_entries_%s[%u] = {", m->name,
            (unsigned)(m->span / 2));
    for (uint32_t w = 0; w < m->span / 2; ++w) {
        const rc_insn *ri = rc_insn_at(m, start + 2 * w);
        unsigned function = 0;
        unsigned opcode = 0;

        if (ri != NULL && !ri->interpreted && ri->function != RC_NO_FUNCTION) {
            function = ri->function + 1;
            opcode = ri->insn.opcode;
        }
        fprintf(out->tables, "%s{%u, 0x%04X},", w % 8 == 0 ? "\n    " : " ", function, opcode);
    }
    fprintf(out->tables, "\n};\n");
    fprintf(out->tables, "\nstatic const uint32_t v2n_function_entries_%s[%zu] = {", m->name,
            m->function_count);
    for (size_t f = 0; f < m->function_count; ++f) {
        fprintf(out->tables, "%s0x%06X,", f % 8 == 0 ? "\n    " : " ",
                (unsigned)m->functions[f].entry);
    }
    fprintf(out->tables, "\n};\n");
    fprintf(out->tables, "\nv2_native_rewrite *v2n_rewrites_%s[%zu];\n", m->name,
            m->function_count);
    fprintf(out->tables,
            "\nconst v2_native_module v2n_module_%s = {\n"
            "    \"%s\", 0x%08Xu, %uu, %s, 0x%06Xu, %uu, %uu, %uu, %uu,\n"
            "    v2n_entries_%s, v2n_functions_%s, %zuu, %zuu, %s%s,\n"
            "    0x%06Xu, v2n_function_entries_%s, v2n_rewrites_%s\n};\n",
            m->name, m->name, (unsigned)m->file_crc, (unsigned)m->file_size,
            m->relocatable ? "true" : "false", m->relocatable ? 0u : (unsigned)m->link_base,
            (unsigned)m->prologue, (unsigned)m->text_size, (unsigned)m->data_size,
            (unsigned)m->span, m->name, m->name, m->function_count, translated_count,
            m->relocatable ? "&v2n_base_" : "NULL", m->relocatable ? m->name : "",
            (unsigned)m->link_base, m->name, m->name);
    V2_LOGI(LOG_TAG, "%-8s %6zu instructions in %4zu functions, %zu left to the interpreter",
            m->name, translated_count, m->function_count, m->insn_count - translated_count);
}
