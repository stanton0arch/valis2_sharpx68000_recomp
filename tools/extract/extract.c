/*
 * Extraction of the disk images: identification, listing and output files.
 */
#include "extract/extract.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/crc32.h"
#include "base/fs.h"
#include "base/log.h"
#include "base/sha1.h"
#include "extract/sjis.h"
#include "formats/a68.h"
#include "formats/human_exe.h"

#define LOG_TAG "extract"

enum { MAX_DISK_NUMBER = 99, HOST_NAME_CAPACITY = 128 };

static int ascii_upper(int c)
{
    return (c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c;
}

static bool equals_ignore_case(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        if (ascii_upper((unsigned char)*a) != ascii_upper((unsigned char)*b)) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == *b;
}

static bool has_extension(const char *name, const char *extension)
{
    const size_t length = strlen(name);
    const size_t ext_length = strlen(extension);

    return length > ext_length && equals_ignore_case(name + length - ext_length, extension);
}

/* ---------------------------------------------------------------------------------------------
 * Opening and identification
 */

typedef struct find_state {
    const char *name;
    v2_fat_dirent entry;
    bool found;
} find_state;

static bool find_root_file(void *context, const v2_fat_dirent *entry, const char *parent)
{
    find_state *s = context;

    if (parent[0] == '\0' && !entry->deleted &&
        (entry->attributes & (V2_FAT_ATTR_DIRECTORY | V2_FAT_ATTR_VOLUME)) == 0 &&
        equals_ignore_case(entry->name, s->name)) {
        s->entry = *entry;
        s->found = true;
        return false;
    }
    return true;
}

/* The game identifies its disks by the number written in DISKNO.TXT. */
static unsigned read_disk_number(const v2_fat_volume *volume)
{
    find_state s;
    uint8_t *data = NULL;
    size_t size = 0;
    unsigned number = 0;
    size_t i = 0;

    memset(&s, 0, sizeof s);
    s.name = "DISKNO.TXT";
    v2_fat_walk(volume, find_root_file, &s);
    if (!s.found) {
        return 0;
    }
    v2_fat_read(volume, &s.entry, &data, &size);
    while (i < size && data[i] == ' ') {
        ++i;
    }
    for (; i < size && data[i] >= '0' && data[i] <= '9' && number <= MAX_DISK_NUMBER; ++i) {
        number = number * 10 + (unsigned)(data[i] - '0');
    }
    free(data);
    return number;
}

/* Printable OEM string that follows the branch instruction of a Human68k boot sector. */
static void read_boot_oem(const uint8_t *boot, size_t size, char *out, size_t capacity)
{
    size_t n = 0;

    if (size >= 0x12 && boot[0] == 0x60) {
        for (size_t i = 2; i < 0x12 && n + 1 < capacity && boot[i] >= 0x20 && boot[i] < 0x7F; ++i) {
            out[n++] = (char)boot[i];
        }
    }
    while (n > 0 && out[n - 1] == ' ') {
        --n;
    }
    out[n] = '\0';
}

bool extract_open(inventory *inv, size_t disk_index, const char *path, extract_source *source)
{
    inv_disk *d = &inv->disks[disk_index];
    v2_image_status image_status;
    v2_fat_status fat_status;

    memset(source, 0, sizeof *source);
    snprintf(d->image_path, sizeof d->image_path, "%s", path);
    if (!v2_fs_read_file(path, EXTRACT_MAX_IMAGE_SIZE, &source->file, &source->file_size)) {
        snprintf(d->error, sizeof d->error, "cannot read the file: %s", strerror(errno));
        return false;
    }
    d->file_size = source->file_size;
    d->crc32 = v2_crc32(source->file, source->file_size);
    v2_sha1_hex(source->file, source->file_size, d->sha1);

    image_status = v2_disk_image_parse(source->file, source->file_size, &source->image);
    d->container = source->image.container;
    d->media_type = source->image.media_type;
    if (image_status != V2_IMAGE_OK) {
        snprintf(d->error, sizeof d->error, "%s", v2_image_status_text(image_status));
        return false;
    }
    d->tracks_present = source->image.tracks_present;
    d->track_count = source->image.track_count;
    d->trailing_bytes = source->image.trailing_bytes;
    d->sector_count = source->image.sector_count;
    d->sector_size = source->image.geometry.sector_size;
    read_boot_oem(source->image.data, source->image.size, d->boot_oem, sizeof d->boot_oem);

    fat_status = v2_fat_mount(&source->volume, source->image.data, source->image.size);
    if (fat_status != V2_FAT_OK) {
        snprintf(d->error, sizeof d->error, "%s", v2_fat_status_text(fat_status));
        return false;
    }
    d->layout = source->volume.layout;
    d->layout_source = source->volume.source;
    d->number = read_disk_number(&source->volume);
    d->number_from_disk = d->number != 0;
    d->readable = true;
    return true;
}

void extract_close(extract_source *source)
{
    v2_disk_image_free(&source->image);
    free(source->file);
    memset(source, 0, sizeof *source);
}

bool extract_assign_numbers(inventory *inv, extract_source *sources)
{
    const size_t count = inv->disk_count;
    bool used[MAX_DISK_NUMBER + 1] = {false};
    bool *guessed = calloc(count > 0 ? count : 1, sizeof *guessed);
    size_t *order = calloc(count > 0 ? count : 1, sizeof *order);
    inv_disk *disks = calloc(count > 0 ? count : 1, sizeof *disks);
    extract_source *sorted = calloc(count > 0 ? count : 1, sizeof *sorted);
    bool ok = guessed != NULL && order != NULL && disks != NULL && sorted != NULL;

    for (size_t i = 0; ok && i < count; ++i) {
        inv_disk *d = &inv->disks[i];

        if (d->number_from_disk && d->number <= MAX_DISK_NUMBER && !used[d->number]) {
            used[d->number] = true;
        } else {
            if (d->number_from_disk) {
                inventory_warn(inv, INV_NO_DISK,
                               "%s: DISKNO.TXT gives disk %u, which is out of range or already "
                               "taken",
                               v2_path_file_name(d->image_path), d->number);
            }
            d->number = 0;
            d->number_from_disk = false;
        }
    }
    for (size_t i = 0; ok && i < count; ++i) {
        inv_disk *d = &inv->disks[i];
        unsigned next = 1;

        if (d->number != 0) {
            continue;
        }
        while (next <= MAX_DISK_NUMBER && used[next]) {
            ++next;
        }
        if (next > MAX_DISK_NUMBER) {
            ok = false;
            break;
        }
        used[next] = true;
        d->number = next;
        guessed[i] = d->readable;
    }
    for (size_t i = 0; ok && i < count; ++i) {
        snprintf(inv->disks[i].folder, sizeof inv->disks[i].folder, "disk%u", inv->disks[i].number);
        order[i] = i;
    }
    /* Insertion sort by disk number: the list is short. */
    for (size_t i = 1; ok && i < count; ++i) {
        const size_t moving = order[i];
        size_t j = i;

        while (j > 0 && inv->disks[order[j - 1]].number > inv->disks[moving].number) {
            order[j] = order[j - 1];
            --j;
        }
        order[j] = moving;
    }
    if (ok) {
        bool *was_guessed = guessed;

        for (size_t i = 0; i < count; ++i) {
            disks[i] = inv->disks[order[i]];
            sorted[i] = sources[order[i]];
        }
        memcpy(inv->disks, disks, count * sizeof *disks);
        memcpy(sources, sorted, count * sizeof *sorted);
        for (size_t i = 0; i < count; ++i) {
            if (was_guessed[order[i]]) {
                inventory_warn(inv, (int)i, "no usable DISKNO.TXT, numbered %u by position",
                               inv->disks[i].number);
            }
        }
    }
    free(guessed);
    free(order);
    free(disks);
    free(sorted);
    return ok;
}

/* ---------------------------------------------------------------------------------------------
 * Contents
 */

typedef struct extract_ctx {
    inventory *inv;
    int disk;
    inv_disk *info;
    const extract_source *source;
    const extract_options *options;
    size_t first_item; /* first inventory item of this disk */
} extract_ctx;

typedef struct content_info {
    char description[INV_TEXT_CAPACITY];
    bool program;
    v2_exe_info exe;
    bool text;
    sjis_text_info text_info;
} content_info;

typedef struct packed_info {
    bool header_ok;
    bool packed; /* header valid and stream decoded exactly */
    v2_a68_header header;
    v2_a68_result result;
    uint8_t *data; /* unpacked bytes, owned; free it in every case */
} packed_info;

static void describe_program(const v2_exe_info *e, char *out, size_t capacity)
{
    if (e->format == V2_EXE_X) {
        snprintf(out, capacity, ".X program: text %u, data %u, bss %u bytes, %zu relocations",
                 (unsigned)e->text_size, (unsigned)e->data_size, (unsigned)e->bss_size,
                 e->reloc_count);
    } else {
        snprintf(out, capacity, ".Z program for $%06X: text %u, data %u, bss %u bytes",
                 (unsigned)e->base, (unsigned)e->text_size, (unsigned)e->data_size,
                 (unsigned)e->bss_size);
    }
}

static void describe_data(const uint8_t *data, size_t size, content_info *info)
{
    const v2_exe_format format = v2_exe_detect(data, size);
    size_t letters = 0;

    memset(info, 0, sizeof *info);
    if (size == 0) {
        snprintf(info->description, sizeof info->description, "empty");
        return;
    }
    if (format != V2_EXE_UNKNOWN) {
        const v2_exe_status status = v2_exe_parse(data, size, &info->exe);

        if (status == V2_EXE_OK) {
            info->program = true;
            describe_program(&info->exe, info->description, sizeof info->description);
            return;
        }
        if (format == V2_EXE_X) {
            snprintf(info->description, sizeof info->description,
                     "data (\"HU\" header rejected: %s)", v2_exe_status_text(status));
            return;
        }
        /* 0x601A is also a plain branch instruction: carry on with the other checks. */
    }
    if (sjis_looks_like_text(data, size, &info->text_info)) {
        info->text = true;
        snprintf(info->description, sizeof info->description, "Shift-JIS text, %zu lines",
                 info->text_info.lines);
        return;
    }
    /* A short upper-case tag such as "MZ" or "PRISM" often identifies a data format. */
    while (letters < size && letters < 8 &&
           ((data[letters] >= 'A' && data[letters] <= 'Z') ||
            (letters > 0 && data[letters] >= '0' && data[letters] <= '9'))) {
        ++letters;
    }
    if (letters >= 2) {
        snprintf(info->description, sizeof info->description, "data, starts with \"%.*s\"",
                 (int)letters, (const char *)data);
    } else {
        snprintf(info->description, sizeof info->description, "data");
    }
}

static bool try_unpack(const uint8_t *data, size_t size, packed_info *p)
{
    memset(p, 0, sizeof *p);
    p->header_ok = v2_a68_read_header(data, size, &p->header);
    if (!p->header_ok) {
        return false;
    }
    p->data = malloc(p->header.unpacked_size > 0 ? p->header.unpacked_size : 1);
    if (p->data == NULL) {
        return false;
    }
    p->result = v2_a68_unpack(data, size, p->data, p->header.unpacked_size);
    p->packed = p->result.status == V2_A68_OK;
    return p->packed;
}

static bool output_taken(const extract_ctx *x, const char *relative)
{
    for (size_t i = x->first_item; i < x->inv->item_count; ++i) {
        if (equals_ignore_case(x->inv->items[i].output, relative)) {
            return true;
        }
    }
    return false;
}

/* Adds ~2, ~3... before the extension until no other output of the disk has the name. */
static void make_unique(const extract_ctx *x, char *relative, size_t capacity)
{
    char candidate[INV_OUTPUT_CAPACITY];
    const char *name = v2_path_file_name(relative);
    const char *dot = strrchr(name, '.');
    const size_t stem = (dot != NULL && dot != name) ? (size_t)(dot - relative) : strlen(relative);

    if (!output_taken(x, relative)) {
        return;
    }
    for (unsigned n = 2; n < 1000; ++n) {
        snprintf(candidate, sizeof candidate, "%.*s~%u%s", (int)stem, relative, n, relative + stem);
        if (!output_taken(x, candidate)) {
            snprintf(relative, capacity, "%s", candidate);
            return;
        }
    }
}

/* Writes an output file and records its relative path in item->output. */
static bool write_output(extract_ctx *x, inv_item *item, const char *relative, const void *data,
                         size_t size)
{
    char full[V2_PATH_CAPACITY];
    char parent[V2_PATH_CAPACITY];

    if (x->options->output_dir == NULL) {
        return true; /* listing only */
    }
    snprintf(item->output, sizeof item->output, "%s", relative);
    make_unique(x, item->output, sizeof item->output);
    if (strcmp(item->output, relative) != 0) {
        inventory_warn(x->inv, x->disk, "%s is already used, written as %s", relative,
                       item->output);
    }
    errno = 0;
    if (!v2_path_join(full, sizeof full, x->options->output_dir, item->output) ||
        !v2_path_parent(parent, sizeof parent, full) || !v2_fs_make_dirs(parent) ||
        !v2_fs_write_file(full, data, size)) {
        inventory_warn(x->inv, x->disk, "cannot write %s: %s", item->output,
                       errno != 0 ? strerror(errno) : "path too long");
        item->output[0] = '\0';
        return false;
    }
    ++x->info->files_written;
    x->info->bytes_written += size;
    return true;
}

static void make_dir_output(extract_ctx *x, const char *relative)
{
    char full[V2_PATH_CAPACITY];

    if (x->options->output_dir == NULL) {
        return;
    }
    if (!v2_path_join(full, sizeof full, x->options->output_dir, relative) ||
        !v2_fs_make_dirs(full)) {
        inventory_warn(x->inv, x->disk, "cannot create %s: %s", relative, strerror(errno));
    }
}

static void item_from_entry(inv_item *item, const extract_ctx *x, inv_kind kind,
                            const v2_fat_dirent *entry, const char *display_path)
{
    inv_item_init(item, x->disk, kind);
    snprintf(item->path, sizeof item->path, "%s", display_path);
    item->has_entry = true;
    item->date = entry->date;
    item->time = entry->time;
    item->attributes = entry->attributes;
    item->size = entry->size;
}

static void log_item(const extract_ctx *x, const inv_item *item)
{
    V2_LOGD(LOG_TAG, "%s: %-9s %s, %llu bytes: %s%s%s", x->info->folder, inv_kind_name(item->kind),
            item->path, (unsigned long long)item->size, item->content,
            item->note[0] != '\0' ? " - " : "", item->note);
}

static void push_item(extract_ctx *x, const inv_item *item)
{
    log_item(x, item);
    inventory_push(x->inv, item);
}

static void add_text_copy(extract_ctx *x, const char *display_path, const uint8_t *data,
                          size_t size, const sjis_text_info *info, const char *relative)
{
    inv_item item;
    uint8_t *utf8 = NULL;
    size_t utf8_size = 0;
    size_t replaced = 0;

    inv_item_init(&item, x->disk, INV_TEXT);
    snprintf(item.path, sizeof item.path, "%s", display_path);
    item.text = true;
    item.text_lines = info->lines;
    if (!sjis_to_utf8(data, size, true, &utf8, &utf8_size, &replaced)) {
        inventory_warn(x->inv, x->disk, "%s: out of memory converting the text", display_path);
        return;
    }
    inv_item_hash(&item, utf8, utf8_size);
    snprintf(item.content, sizeof item.content, "UTF-8 text, %zu lines", info->lines);
    if (replaced > 0) {
        snprintf(item.note, sizeof item.note, "%zu characters could not be converted (U+FFFD)",
                 replaced);
    }
    write_output(x, &item, relative, utf8, utf8_size);
    ++x->info->texts;
    push_item(x, &item);
    free(utf8);
}

static const char *unpacked_suffix(const content_info *inner)
{
    if (inner->program) {
        return (inner->exe.format == V2_EXE_Z) ? ".z" : ".x";
    }
    return inner->text ? ".txt" : ".bin";
}

static void handle_file(extract_ctx *x, const v2_fat_dirent *entry, const char *display_path,
                        const char *host_path)
{
    const char *folder = x->info->folder;
    inv_item item;
    uint8_t *data = NULL;
    size_t size = 0;
    const v2_fat_status status = v2_fat_read(&x->source->volume, entry, &data, &size);
    content_info content;
    packed_info packed;
    char relative[INV_OUTPUT_CAPACITY];

    item_from_entry(&item, x, INV_FILE, entry, display_path);
    if (status != V2_FAT_OK) {
        inventory_warn(x->inv, x->disk, "%s: %s", display_path, v2_fat_status_text(status));
        snprintf(item.note, sizeof item.note, "%s", v2_fat_status_text(status));
    }
    if (data == NULL) {
        push_item(x, &item);
        return;
    }
    inv_item_hash(&item, data, size);
    snprintf(relative, sizeof relative, "%s/files/%s", folder, host_path);

    if (try_unpack(data, size, &packed)) {
        content_info inner;
        inv_item unpacked;
        const size_t unpacked_size = packed.header.unpacked_size;

        describe_data(packed.data, unpacked_size, &inner);
        item.packed = true;
        item.packed_size = packed.header.packed_size;
        snprintf(item.content, sizeof item.content, "A68 packed, %u -> %u bytes: %s",
                 (unsigned)packed.header.packed_size, (unsigned)unpacked_size, inner.description);
        ++x->info->packed;
        write_output(x, &item, relative, data, size);
        push_item(x, &item);

        inv_item_init(&unpacked, x->disk, INV_UNPACKED);
        snprintf(unpacked.path, sizeof unpacked.path, "%s", display_path);
        inv_item_hash(&unpacked, packed.data, unpacked_size);
        unpacked.packed = true;
        unpacked.packed_size = packed.header.packed_size;
        snprintf(unpacked.content, sizeof unpacked.content, "%s", inner.description);
        unpacked.program = inner.program;
        unpacked.exe = inner.exe;
        unpacked.text = inner.text;
        unpacked.text_lines = inner.text_info.lines;
        if (packed.result.undefined_reads > 0) {
            snprintf(unpacked.note, sizeof unpacked.note,
                     "%zu bytes copied from the uninitialised window",
                     packed.result.undefined_reads);
            inventory_warn(x->inv, x->disk, "%s: %s", display_path, unpacked.note);
        }
        snprintf(relative, sizeof relative, "%s/unpacked/%s%s", folder, host_path,
                 unpacked_suffix(&inner));
        write_output(x, &unpacked, relative, packed.data, unpacked_size);
        x->info->programs += inner.program ? 1u : 0u;
        push_item(x, &unpacked);
        if (inner.text) {
            snprintf(relative, sizeof relative, "%s/text/%s.txt", folder, host_path);
            add_text_copy(x, display_path, packed.data, unpacked_size, &inner.text_info, relative);
        }
    } else {
        if (has_extension(entry->name, ".A68")) {
            ++x->info->packed_failed;
            inventory_warn(x->inv, x->disk, "%s: not a valid packed file (%s)", display_path,
                           packed.header_ok ? v2_a68_status_text(packed.result.status)
                                            : "header does not match the file");
        }
        describe_data(data, size, &content);
        snprintf(item.content, sizeof item.content, "%s", content.description);
        item.program = content.program;
        item.exe = content.exe;
        item.text = content.text;
        item.text_lines = content.text_info.lines;
        x->info->programs += content.program ? 1u : 0u;
        write_output(x, &item, relative, data, size);
        push_item(x, &item);
        if (content.text) {
            snprintf(relative, sizeof relative, "%s/text/%s", folder, host_path);
            add_text_copy(x, display_path, data, size, &content.text_info, relative);
        }
    }
    free(packed.data);
    free(data);
}

static void handle_deleted(extract_ctx *x, const v2_fat_dirent *entry, const char *display_path,
                           const char *host_path)
{
    inv_item item;
    uint8_t *data = NULL;
    size_t size = 0;
    v2_fat_recovery how = V2_FAT_RECOVERY_LOST;
    v2_fat_status status;
    content_info content;
    packed_info packed;
    char relative[INV_OUTPUT_CAPACITY];

    item_from_entry(&item, x, INV_DELETED, entry, display_path);
    if ((entry->attributes & V2_FAT_ATTR_DIRECTORY) != 0) {
        snprintf(item.content, sizeof item.content, "directory");
        snprintf(item.note, sizeof item.note, "deleted directory, not recovered");
        push_item(x, &item);
        return;
    }
    if (!x->options->recover) {
        snprintf(item.note, sizeof item.note, "not recovered (--no-recover)");
        push_item(x, &item);
        return;
    }
    status = v2_fat_recover(&x->source->volume, entry, &data, &size, &how);
    if (status != V2_FAT_OK) {
        inventory_warn(x->inv, x->disk, "%s: %s", display_path, v2_fat_status_text(status));
    }
    if (how == V2_FAT_RECOVERY_PARTIAL) {
        snprintf(item.note, sizeof item.note, "partial: %zu of %u bytes (later clusters reused)",
                 size, (unsigned)entry->size);
        ++x->info->recovered_partial;
    } else {
        snprintf(item.note, sizeof item.note, "%s", v2_fat_recovery_text(how));
        if (how == V2_FAT_RECOVERY_BACKUP_CHAIN || how == V2_FAT_RECOVERY_CONTIGUOUS) {
            ++x->info->recovered_full;
        } else if (how == V2_FAT_RECOVERY_LOST) {
            ++x->info->recovered_lost;
        }
    }
    if (data == NULL || size == 0) {
        push_item(x, &item);
        free(data);
        return;
    }
    inv_item_hash(&item, data, size);
    if (try_unpack(data, size, &packed)) {
        content_info inner;

        describe_data(packed.data, packed.header.unpacked_size, &inner);
        snprintf(item.content, sizeof item.content, "A68 packed, %u -> %u bytes: %s",
                 (unsigned)packed.header.packed_size, (unsigned)packed.header.unpacked_size,
                 inner.description);
        memset(&content, 0, sizeof content);
    } else {
        describe_data(data, size, &content);
        snprintf(item.content, sizeof item.content, "%s", content.description);
    }
    free(packed.data);
    snprintf(relative, sizeof relative, "%s/deleted/%s", x->info->folder, host_path);
    write_output(x, &item, relative, data, size);
    push_item(x, &item);
    if (content.text) {
        snprintf(relative, sizeof relative, "%s/deleted/%s.utf8.txt", x->info->folder, host_path);
        add_text_copy(x, display_path, data, size, &content.text_info, relative);
    }
    free(data);
}

/* Host form of a raw '/'-separated directory path. */
static void host_path_of(const char *raw, char *out, size_t capacity)
{
    size_t length = 0;

    out[0] = '\0';
    while (*raw != '\0') {
        const char *end = strchr(raw, '/');
        const size_t part = (end != NULL) ? (size_t)(end - raw) : strlen(raw);
        char component[V2_FAT_NAME_CAPACITY];
        char host[HOST_NAME_CAPACITY];
        const size_t copy = (part < sizeof component) ? part : sizeof component - 1;
        int written;

        memcpy(component, raw, copy);
        component[copy] = '\0';
        sjis_host_name(component, false, host, sizeof host);
        written = snprintf(out + length, capacity - length, "%s%s", length > 0 ? "/" : "", host);
        if (written < 0 || (size_t)written >= capacity - length) {
            return;
        }
        length += (size_t)written;
        raw += part;
        if (*raw == '/') {
            ++raw;
        }
    }
}

static bool visit_entry(void *context, const v2_fat_dirent *entry, const char *parent)
{
    extract_ctx *x = context;
    char display_parent[INV_PATH_CAPACITY];
    char display_name[HOST_NAME_CAPACITY];
    char display_path[INV_PATH_CAPACITY];
    char host_parent[INV_OUTPUT_CAPACITY];
    char host_name[HOST_NAME_CAPACITY];
    char host_path[INV_OUTPUT_CAPACITY];

    sjis_display_name(parent, false, display_parent, sizeof display_parent);
    sjis_display_name(entry->name, entry->deleted, display_name, sizeof display_name);
    snprintf(display_path, sizeof display_path, "%s%s%s", display_parent,
             display_parent[0] != '\0' ? "/" : "", display_name);
    host_path_of(parent, host_parent, sizeof host_parent);
    sjis_host_name(entry->name, entry->deleted, host_name, sizeof host_name);
    snprintf(host_path, sizeof host_path, "%s%s%s", host_parent, host_parent[0] != '\0' ? "/" : "",
             host_name);

    if (entry->deleted) {
        handle_deleted(x, entry, display_path, host_path);
    } else if ((entry->attributes & V2_FAT_ATTR_VOLUME) != 0) {
        inv_item item;

        item_from_entry(&item, x, INV_LABEL, entry, display_path);
        snprintf(item.content, sizeof item.content, "volume label");
        push_item(x, &item);
    } else if ((entry->attributes & V2_FAT_ATTR_DIRECTORY) != 0) {
        inv_item item;
        char relative[INV_OUTPUT_CAPACITY];

        item_from_entry(&item, x, INV_DIRECTORY, entry, display_path);
        item.size = 0;
        snprintf(item.content, sizeof item.content, "directory");
        snprintf(relative, sizeof relative, "%s/files/%s", x->info->folder, host_path);
        make_dir_output(x, relative);
        push_item(x, &item);
    } else {
        handle_file(x, entry, display_path, host_path);
    }
    return true;
}

static void handle_boot_sector(extract_ctx *x)
{
    const v2_disk_image *image = &x->source->image;
    inv_item item;
    char relative[INV_OUTPUT_CAPACITY];

    inv_item_init(&item, x->disk, INV_BOOT_SECTOR);
    snprintf(item.path, sizeof item.path, "boot sector");
    inv_item_hash(&item, image->data, image->geometry.sector_size);
    if (x->info->layout_source == V2_FAT_LAYOUT_BOOT_SECTOR) {
        snprintf(item.content, sizeof item.content, "boot program and BPB, OEM \"%s\"",
                 x->info->boot_oem);
    } else {
        snprintf(item.content, sizeof item.content, "no BPB: the sector holds other data");
    }
    snprintf(relative, sizeof relative, "%s/boot_sector.bin", x->info->folder);
    write_output(x, &item, relative, image->data, image->geometry.sector_size);
    push_item(x, &item);
}

/* Concatenates the free clusters, which may hold remains of deleted files. */
static void handle_free_space(extract_ctx *x)
{
    const v2_fat_volume *volume = &x->source->volume;
    const v2_fat_layout *l = &volume->layout;
    const size_t cluster_size = volume->cluster_size;
    unsigned *clusters = malloc(((size_t)l->cluster_count + 1) * sizeof *clusters);
    const size_t count =
        (clusters != NULL) ? v2_fat_free_clusters(volume, clusters, l->cluster_count) : 0;
    uint8_t *data = NULL;
    char *map = NULL;
    size_t map_length = 0;
    const size_t map_capacity = 256 + count * 64;
    inv_item item;
    char relative[INV_OUTPUT_CAPACITY];

    if (count == 0) {
        free(clusters);
        return;
    }
    data = malloc(count * cluster_size);
    map = malloc(map_capacity);
    if (data == NULL || map == NULL) {
        inventory_warn(x->inv, x->disk, "out of memory while reading the free space");
        free(data);
        free(map);
        free(clusters);
        return;
    }
    map_length +=
        (size_t)snprintf(map + map_length, map_capacity - map_length,
                         "Free clusters of %s, in the order of free_space.bin.\n"
                         "Cluster size %zu bytes; cluster N starts at sector %u + (N - "
                         "2) * %u.\n\noffset    clusters\n",
                         x->info->folder, cluster_size, l->data_start, l->sectors_per_cluster);
    for (size_t i = 0; i < count;) {
        size_t run = 1;

        while (i + run < count && clusters[i + run] == clusters[i] + run) {
            ++run;
        }
        for (size_t k = 0; k < run; ++k) {
            memcpy(data + (i + k) * cluster_size, v2_fat_cluster_data(volume, clusters[i + k]),
                   cluster_size);
        }
        map_length +=
            (size_t)snprintf(map + map_length, map_capacity - map_length, "0x%06zx  %u-%u (%zu)\n",
                             i * cluster_size, clusters[i], clusters[i] + (unsigned)run - 1, run);
        i += run;
    }

    inv_item_init(&item, x->disk, INV_FREE_SPACE);
    snprintf(item.path, sizeof item.path, "free clusters");
    inv_item_hash(&item, data, count * cluster_size);
    snprintf(item.content, sizeof item.content, "%zu free clusters, map in free_space.txt", count);
    snprintf(relative, sizeof relative, "%s/free_space.bin", x->info->folder);
    if (write_output(x, &item, relative, data, count * cluster_size) &&
        x->options->output_dir != NULL) {
        inv_item map_item;

        inv_item_init(&map_item, x->disk, INV_FREE_SPACE);
        snprintf(relative, sizeof relative, "%s/free_space.txt", x->info->folder);
        write_output(x, &map_item, relative, map, map_length);
    }
    push_item(x, &item);
    free(map);
    free(data);
    free(clusters);
}

bool extract_contents(inventory *inv, size_t disk_index, const extract_source *source,
                      const extract_options *options)
{
    extract_ctx x;
    inv_disk *d = &inv->disks[disk_index];
    const v2_fat_stats *s = &d->stats;
    v2_fat_status status;

    x.inv = inv;
    x.disk = (int)disk_index;
    x.info = d;
    x.source = source;
    x.options = options;
    x.first_item = inv->item_count;

    d->scan_status = v2_fat_scan(&source->volume, &d->stats);
    if (d->scan_status != V2_FAT_OK) {
        inventory_warn(inv, x.disk, "file system scan: %s", v2_fat_status_text(d->scan_status));
    }
    if (s->clusters_lost > 0 || s->clusters_shared > 0 || s->broken_chains > 0) {
        inventory_warn(inv, x.disk, "%u lost clusters, %u shared clusters, %u broken chains",
                       s->clusters_lost, s->clusters_shared, s->broken_chains);
    }
    V2_LOGI(LOG_TAG, "%s: %s - %s %s, %u/%u tracks, %s", d->folder,
            v2_path_file_name(d->image_path), v2_image_container_name(d->container),
            v2_dim_media_name(d->media_type), d->tracks_present, d->track_count,
            d->layout_source == V2_FAT_LAYOUT_BOOT_SECTOR ? "layout from the BPB"
                                                          : "no BPB, standard 2HD layout");

    handle_boot_sector(&x);
    status = v2_fat_walk(&source->volume, visit_entry, &x);
    if (status != V2_FAT_OK) {
        inventory_warn(inv, x.disk, "directory tree: %s", v2_fat_status_text(status));
    }
    if (options->recover) {
        handle_free_space(&x);
    }
    V2_LOGI(LOG_TAG,
            "%s: %u files, %u %s, %u deleted entries (%u recovered, %u partial, %u lost), %u "
            "packed, %u programs, %u texts",
            d->folder, s->files, s->directories, s->directories == 1 ? "directory" : "directories",
            s->deleted, d->recovered_full, d->recovered_partial, d->recovered_lost, d->packed,
            d->programs, d->texts);
    return true;
}
