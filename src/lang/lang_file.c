/*
 * The text files of a language (see lang_file.h).
 */
#include "lang/lang_file.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"

enum { MAX_FILE_SIZE = 4 * 1024 * 1024 };

typedef struct parser {
    v2_lang_file *f;
    const char *path;
    v2_lang_report report;
    void *context;
    unsigned line;
    v2_lang_entry *current; /* the entry quoted lines go on with, NULL when none */
    v2_lang_entry *numbers; /* the entry lines of numbers go on with, NULL when none */
    bool out_of_memory;
} parser;

static void report(parser *p, const char *what)
{
    if (p->report != NULL) {
        p->report(p->context, p->path, p->line, what);
    }
}

static char *copy_range(const char *from, size_t size)
{
    char *s = malloc(size + 1);

    if (s != NULL) {
        memcpy(s, from, size);
        s[size] = '\0';
    }
    return s;
}

static void free_entry(v2_lang_entry *e)
{
    free(e->id);
    for (size_t i = 0; i < e->line_count; ++i) {
        free(e->lines[i]);
    }
    free(e->lines);
    free(e->numbers);
    memset(e, 0, sizeof *e);
}

static bool is_space(char c)
{
    return c == ' ' || c == '\t';
}

static bool is_id_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
           c == '_' || c == '-';
}

/* The quoted line at s (up to end): its text without the escapes; NULL when malformed. */
static char *parse_quoted(parser *p, const char *s, const char *end)
{
    char *out;
    size_t n = 0;

    if (s == end || *s != '"') {
        report(p, "a text line must be between double quotes");
        return NULL;
    }
    out = malloc((size_t)(end - s));
    if (out == NULL) {
        p->out_of_memory = true;
        return NULL;
    }
    for (++s; s < end; ++s) {
        if (*s == '"') {
            ++s;
            while (s < end && is_space(*s)) {
                ++s;
            }
            if (s < end && *s != '#') {
                report(p, "something follows the closing double quote");
                free(out);
                return NULL;
            }
            out[n] = '\0';
            return out;
        }
        if (*s == '\\') {
            if (s + 1 < end && (s[1] == '"' || s[1] == '\\')) {
                out[n++] = s[1];
                ++s;
                continue;
            }
            report(p, "a backslash must be followed by \" or \\ (write \\\\ for a backslash)");
            free(out);
            return NULL;
        }
        out[n++] = *s;
    }
    report(p, "the closing double quote is missing");
    free(out);
    return NULL;
}

static bool add_line(parser *p, v2_lang_entry *e, char *line)
{
    char **lines = realloc(e->lines, (e->line_count + 1) * sizeof *lines);

    if (lines == NULL) {
        free(line);
        p->out_of_memory = true;
        return false;
    }
    e->lines = lines;
    e->lines[e->line_count++] = line;
    return true;
}

/* The numbers at s (up to end) into e; false when something else is there. */
static bool parse_numbers(parser *p, v2_lang_entry *e, const char *s, const char *end)
{
    while (s < end) {
        char buffer[24];
        size_t n = 0;
        char *stop;
        long value;
        long *numbers;

        while (s < end && is_space(*s)) {
            ++s;
        }
        if (s == end || *s == '#') {
            break;
        }
        while (s < end && !is_space(*s) && *s != '#' && n + 1 < sizeof buffer) {
            buffer[n++] = *s++;
        }
        buffer[n] = '\0';
        value = strtol(buffer, &stop, 0);
        if (n == 0 || *stop != '\0') {
            report(p, "a value is either quoted text or numbers");
            return false;
        }
        numbers = realloc(e->numbers, (e->number_count + 1) * sizeof *numbers);
        if (numbers == NULL) {
            p->out_of_memory = true;
            return false;
        }
        e->numbers = numbers;
        e->numbers[e->number_count++] = value;
    }
    return true;
}

/* The entry of an identifier: the existing one emptied, or a new one. */
static v2_lang_entry *entry_for(parser *p, const char *id, size_t id_size)
{
    v2_lang_file *f = p->f;
    v2_lang_entry *entries;
    char *copy = copy_range(id, id_size);

    if (copy == NULL) {
        p->out_of_memory = true;
        return NULL;
    }
    for (size_t i = 0; i < f->count; ++i) {
        if (strcmp(f->entries[i].id, copy) == 0) {
            report(p, "this identifier was already given: the value below replaces it");
            free_entry(&f->entries[i]);
            f->entries[i].id = copy;
            f->entries[i].line = p->line;
            return &f->entries[i];
        }
    }
    entries = realloc(f->entries, (f->count + 1) * sizeof *entries);
    if (entries == NULL) {
        free(copy);
        p->out_of_memory = true;
        return NULL;
    }
    f->entries = entries;
    memset(&f->entries[f->count], 0, sizeof f->entries[f->count]);
    f->entries[f->count].id = copy;
    f->entries[f->count].line = p->line;
    return &f->entries[f->count++];
}

static void drop_entry(parser *p, v2_lang_entry *e)
{
    v2_lang_file *f = p->f;
    const size_t index = (size_t)(e - f->entries);

    free_entry(e);
    memmove(e, e + 1, (f->count - index - 1) * sizeof *e);
    --f->count;
}

static void parse_line(parser *p, const char *s, const char *end)
{
    const char *id;
    size_t id_size;
    v2_lang_entry *e;

    while (end > s && (end[-1] == '\r' || is_space(end[-1]))) {
        --end;
    }
    while (s < end && is_space(*s)) {
        ++s;
    }
    if (s == end || *s == '#') {
        return; /* blank lines and comments do not end a text */
    }
    if (*s == '"') {
        char *line;

        if (p->current == NULL) {
            report(p, "a quoted line must follow an identifier and its equals sign");
            return;
        }
        line = parse_quoted(p, s, end);
        if (line != NULL) {
            add_line(p, p->current, line);
        }
        return;
    }
    /* More numbers of the entry above (a line of numbers alone). */
    if (p->numbers != NULL && ((*s >= '0' && *s <= '9') || *s == '-') &&
        memchr(s, '=', (size_t)(end - s)) == NULL) {
        if (!parse_numbers(p, p->numbers, s, end)) {
            drop_entry(p, p->numbers);
            p->numbers = NULL;
        }
        return;
    }
    p->current = NULL;
    p->numbers = NULL;
    id = s;
    while (s < end && is_id_char(*s)) {
        ++s;
    }
    id_size = (size_t)(s - id);
    while (s < end && is_space(*s)) {
        ++s;
    }
    if (id_size == 0 || s == end || *s != '=') {
        report(p, "expected an identifier (letters, digits, '.', '_', '-'), then '='");
        return;
    }
    ++s;
    while (s < end && is_space(*s)) {
        ++s;
    }
    e = entry_for(p, id, id_size);
    if (e == NULL) {
        return;
    }
    if (s == end || *s == '#') {
        p->current = e; /* its quoted lines follow */
        return;
    }
    if (*s == '"') {
        char *line = parse_quoted(p, s, end);

        if (line == NULL) {
            drop_entry(p, e);
            return;
        }
        if (add_line(p, e, line)) {
            p->current = e;
        }
        return;
    }
    if (!parse_numbers(p, e, s, end)) {
        drop_entry(p, e);
        return;
    }
    p->numbers = e;
}

bool v2_lang_file_parse(v2_lang_file *f, const char *path, const char *text, size_t size,
                        v2_lang_report report_fn, void *context)
{
    parser p;
    const char *end = text + size;

    memset(f, 0, sizeof *f);
    f->path = copy_range(path, strlen(path));
    if (f->path == NULL) {
        return false;
    }
    memset(&p, 0, sizeof p);
    p.f = f;
    p.path = path;
    p.report = report_fn;
    p.context = context;
    if (size >= 3 && (uint8_t)text[0] == 0xEF && (uint8_t)text[1] == 0xBB &&
        (uint8_t)text[2] == 0xBF) {
        text += 3;
    }
    while (text < end && !p.out_of_memory) {
        const char *eol = memchr(text, '\n', (size_t)(end - text));
        const char *line_end = eol != NULL ? eol : end;

        ++p.line;
        parse_line(&p, text, line_end);
        text = eol != NULL ? eol + 1 : end;
    }
    /* An identifier with neither text nor numbers is an empty text. */
    if (p.out_of_memory) {
        v2_lang_file_free(f);
        return false;
    }
    return true;
}

bool v2_lang_file_load(v2_lang_file *f, const char *path, v2_lang_report report_fn, void *context)
{
    uint8_t *data = NULL;
    size_t size = 0;
    bool ok;

    memset(f, 0, sizeof *f);
    if (!v2_fs_read_file(path, MAX_FILE_SIZE, &data, &size)) {
        return false;
    }
    ok = v2_lang_file_parse(f, path, (const char *)data, size, report_fn, context);
    free(data);
    return ok;
}

const v2_lang_entry *v2_lang_file_find(const v2_lang_file *f, const char *id)
{
    for (size_t i = 0; i < f->count; ++i) {
        if (strcmp(f->entries[i].id, id) == 0) {
            return &f->entries[i];
        }
    }
    return NULL;
}

void v2_lang_file_free(v2_lang_file *f)
{
    for (size_t i = 0; i < f->count; ++i) {
        free_entry(&f->entries[i]);
    }
    free(f->entries);
    free(f->path);
    memset(f, 0, sizeof *f);
}

void v2_lang_write_quoted(FILE *out, const char *utf8)
{
    fputc('"', out);
    for (const char *s = utf8; *s != '\0'; ++s) {
        if (*s == '"' || *s == '\\') {
            fputc('\\', out);
        }
        fputc(*s, out);
    }
    fputc('"', out);
}
