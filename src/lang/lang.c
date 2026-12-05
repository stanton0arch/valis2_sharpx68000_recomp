/*
 * The languages of the game (see lang.h).
 */
#include "lang/lang.h"

#include <stdio.h>
#include <string.h>

#include "base/compiler.h"
#include "base/fs.h"

bool v2_language_find_root(char *out, size_t capacity)
{
    static const char *const relative[] = {"lang", "../lang", "../../lang", "../../../lang",
                                           "../../../../lang"};
    char exe_dir[V2_LANGUAGE_PATH] = "";
    char candidate[V2_LANGUAGE_PATH];

    if (!v2_fs_executable_dir(exe_dir, sizeof exe_dir)) {
        exe_dir[0] = '\0';
    } else if (v2_path_join(candidate, sizeof candidate, exe_dir, relative[0]) &&
               v2_fs_is_dir(candidate)) {
        return v2_fs_absolute(candidate, out, capacity);
    }
    if (v2_fs_is_dir("lang")) {
        return v2_fs_absolute("lang", out, capacity);
    }
    if (exe_dir[0] == '\0') {
        return false;
    }
    for (size_t i = 1; i < V2_ARRAY_COUNT(relative); ++i) {
        if (v2_path_join(candidate, sizeof candidate, exe_dir, relative[i]) &&
            v2_fs_is_dir(candidate)) {
            return v2_fs_absolute(candidate, out, capacity);
        }
    }
    return false;
}

bool v2_language_code_valid(const char *code)
{
    const size_t n = strlen(code);

    if (n == 0 || n >= V2_LANGUAGE_CODE) {
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        const char c = code[i];

        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              (c == '-' && i != 0))) {
            return false;
        }
    }
    return true;
}

bool v2_language_exists(const char *root, const char *code)
{
    char dir[V2_LANGUAGE_PATH];

    return v2_language_code_valid(code) && v2_path_join(dir, sizeof dir, root, code) &&
           v2_fs_is_dir(dir);
}

/* A text of language.txt, copied to out (empty when absent). */
static void meta_text(const v2_lang_file *meta, const char *id, char *out, size_t capacity)
{
    const v2_lang_entry *e = v2_lang_file_find(meta, id);

    out[0] = '\0';
    if (e != NULL && e->line_count != 0) {
        snprintf(out, capacity, "%s", e->lines[0]);
    }
}

bool v2_language_open(v2_language *l, const char *root, const char *code, v2_lang_report report,
                      void *context)
{
    char path[V2_LANGUAGE_PATH];
    char from[V2_LANGUAGE_CODE] = "";
    v2_lang_file meta;

    memset(l, 0, sizeof *l);
    if (!v2_language_exists(root, code) || !v2_path_join(l->dir, sizeof l->dir, root, code)) {
        return false;
    }
    snprintf(l->code, sizeof l->code, "%s", code);
    snprintf(l->name, sizeof l->name, "%s", code);
    if (v2_path_join(path, sizeof path, l->dir, "language.txt") &&
        v2_lang_file_load(&meta, path, report, context)) {
        meta_text(&meta, "name", l->name, sizeof l->name);
        if (l->name[0] == '\0') {
            snprintf(l->name, sizeof l->name, "%s", code);
        }
        meta_text(&meta, "credits", l->credits, sizeof l->credits);
        meta_text(&meta, "pictures", from, sizeof from);
        v2_lang_file_free(&meta);
    }
    snprintf(l->pictures, sizeof l->pictures, "%s", l->dir);
    snprintf(l->pictures_code, sizeof l->pictures_code, "%s", code);
    if (from[0] != '\0' && strcmp(from, code) != 0 &&
        !(v2_path_join(path, sizeof path, l->dir, "images") && v2_fs_is_dir(path)) &&
        v2_language_exists(root, from) && v2_path_join(path, sizeof path, root, from)) {
        snprintf(l->pictures, sizeof l->pictures, "%s", path);
        snprintf(l->pictures_code, sizeof l->pictures_code, "%s", from);
    }
    if (v2_path_join(path, sizeof path, l->dir, "val1.txt")) {
        l->has_val1 = v2_lang_file_load(&l->val1, path, report, context);
    }
    return true;
}

void v2_language_close(v2_language *l)
{
    v2_lang_file_free(&l->val1);
    memset(l, 0, sizeof *l);
}
