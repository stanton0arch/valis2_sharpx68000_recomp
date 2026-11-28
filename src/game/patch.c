/*
 * Disk patches.
 */
#include "game/patch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/crc32.h"
#include "base/log.h"
#include "formats/ips.h"

#define LOG_TAG "patch"

typedef struct compare_context {
    const v2_fat_volume *before;
    const v2_fat_volume *after;
    unsigned changed;
    unsigned added;
} compare_context;

typedef struct find_context {
    const char *parent;
    const char *name;
    v2_fat_dirent entry;
    bool found;
} find_context;

static bool find_entry(void *context, const v2_fat_dirent *entry, const char *parent)
{
    find_context *f = context;

    if (!entry->deleted && (entry->attributes & (V2_FAT_ATTR_DIRECTORY | V2_FAT_ATTR_VOLUME)) == 0 &&
        strcmp(parent, f->parent) == 0 && strcmp(entry->name, f->name) == 0) {
        f->entry = *entry;
        f->found = true;
        return false;
    }
    return true;
}

/* Logs each live file of the patched volume that is new or differs from the original. */
static bool compare_entry(void *context, const v2_fat_dirent *entry, const char *parent)
{
    compare_context *c = context;
    find_context f;
    uint8_t *after = NULL;
    uint8_t *before = NULL;
    size_t after_size = 0;
    size_t before_size = 0;
    bool same;

    if (entry->deleted || (entry->attributes & (V2_FAT_ATTR_DIRECTORY | V2_FAT_ATTR_VOLUME)) != 0) {
        return true;
    }
    memset(&f, 0, sizeof f);
    f.parent = parent;
    f.name = entry->name;
    v2_fat_walk(c->before, find_entry, &f);
    if (!f.found) {
        ++c->added;
        V2_LOGI(LOG_TAG, "  added: %s%s%s (%u bytes)", parent, parent[0] ? "/" : "", entry->name,
                (unsigned)entry->size);
        return true;
    }
    v2_fat_read(c->after, entry, &after, &after_size);
    v2_fat_read(c->before, &f.entry, &before, &before_size);
    same = after_size == before_size &&
           (after_size == 0 || (after != NULL && before != NULL &&
                                memcmp(after, before, after_size) == 0));
    if (!same) {
        ++c->changed;
        V2_LOGI(LOG_TAG, "  changed: %s%s%s (%zu -> %zu bytes)", parent, parent[0] ? "/" : "",
                entry->name, before_size, after_size);
    }
    free(after);
    free(before);
    return true;
}

bool game_patch_disk(v2_disk_set *set, unsigned disk, const uint8_t *patch, size_t patch_size,
                     game_patch_result *result, char *message, size_t capacity)
{
    v2_game_disk *d = NULL;
    v2_ips_report report;
    v2_ips_status status;
    uint8_t *original;
    v2_fat_volume before;
    v2_fat_status fat;

    memset(result, 0, sizeof *result);
    for (size_t i = 0; i < set->count; ++i) {
        if (set->disks[i].number == disk && set->disks[i].mounted) {
            d = &set->disks[i];
        }
    }
    if (d == NULL) {
        snprintf(message, capacity, "disk %u is not mounted", disk);
        return false;
    }
    status = v2_ips_check(patch, patch_size, d->image.size, &report);
    if (status != V2_IPS_OK) {
        snprintf(message, capacity, "%s", v2_ips_status_text(status));
        return false;
    }
    original = malloc(d->image.size);
    if (original == NULL) {
        snprintf(message, capacity, "not enough memory");
        return false;
    }
    memcpy(original, d->image.data, d->image.size);
    v2_ips_apply(patch, patch_size, d->image.data, d->image.size, &report);
    fat = v2_fat_mount(&d->volume, d->image.data, d->image.size);
    if (fat != V2_FAT_OK) {
        /* The patched disk has no usable file system: put the original back. */
        memcpy(d->image.data, original, d->image.size);
        v2_fat_mount(&d->volume, d->image.data, d->image.size);
        free(original);
        snprintf(message, capacity, "the patched disk has no file system (%s)",
                 v2_fat_status_text(fat));
        return false;
    }
    result->crc32 = v2_crc32(patch, patch_size);
    result->records = report.records;
    result->bytes_changed = report.bytes_changed;
    V2_LOGI(LOG_TAG,
            "disk %u patched in memory: %zu records, %zu bytes changed in $%06zX-$%06zX "
            "(patch CRC32 %08X)",
            disk, report.records, report.bytes_changed, report.lowest, report.highest,
            result->crc32);
    if (v2_fat_mount(&before, original, d->image.size) == V2_FAT_OK) {
        compare_context c;

        memset(&c, 0, sizeof c);
        c.before = &before;
        c.after = &d->volume;
        v2_fat_walk(&d->volume, compare_entry, &c);
        result->files_added = c.added;
        result->files_changed = c.changed;
    }
    free(original);
    return true;
}
