/*
 * Inventory of the disk images and its reports.
 */
#include "extract/inventory.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "base/crc32.h"
#include "base/log.h"
#include "v2_version.h"

#define LOG_TAG "extract"

enum { MAX_PATH_COLUMN = 44 };

bool inventory_init(inventory *inv, size_t disk_count)
{
    memset(inv, 0, sizeof *inv);
    inv->disks = calloc(disk_count > 0 ? disk_count : 1, sizeof *inv->disks);
    if (inv->disks == NULL) {
        return false;
    }
    inv->disk_count = disk_count;
    return true;
}

void inventory_free(inventory *inv)
{
    free(inv->disks);
    free(inv->items);
    free(inv->warnings);
    memset(inv, 0, sizeof *inv);
}

bool inventory_push(inventory *inv, const inv_item *item)
{
    if (inv->item_count == inv->item_capacity) {
        const size_t capacity = (inv->item_capacity == 0) ? 1024 : inv->item_capacity * 2;
        inv_item *bigger = realloc(inv->items, capacity * sizeof *bigger);

        if (bigger == NULL) {
            V2_LOGE(LOG_TAG, "out of memory while recording %s", item->path);
            return false;
        }
        inv->items = bigger;
        inv->item_capacity = capacity;
    }
    inv->items[inv->item_count++] = *item;
    return true;
}

void inventory_warn(inventory *inv, int disk, const char *format, ...)
{
    char message[INV_TEXT_CAPACITY];
    char line[INV_TEXT_CAPACITY];
    va_list args;

    va_start(args, format);
    vsnprintf(message, sizeof message, format, args);
    va_end(args);
    if (disk >= 0 && (size_t)disk < inv->disk_count) {
        snprintf(line, sizeof line, "%s: %s", inv->disks[disk].folder, message);
    } else {
        snprintf(line, sizeof line, "%s", message);
    }
    V2_LOGW(LOG_TAG, "%s", line);

    if (inv->warning_count == inv->warning_capacity) {
        const size_t capacity = (inv->warning_capacity == 0) ? 16 : inv->warning_capacity * 2;
        char (*bigger)[INV_TEXT_CAPACITY] = realloc(inv->warnings, capacity * sizeof *bigger);

        if (bigger == NULL) {
            return;
        }
        inv->warnings = bigger;
        inv->warning_capacity = capacity;
    }
    memcpy(inv->warnings[inv->warning_count++], line, sizeof line);
}

void inv_item_init(inv_item *item, int disk, inv_kind kind)
{
    memset(item, 0, sizeof *item);
    item->disk = disk;
    item->kind = kind;
}

void inv_item_hash(inv_item *item, const void *data, size_t size)
{
    item->size = size;
    item->crc32 = v2_crc32(data, size);
    v2_sha1_hex(data, size, item->sha1);
    item->hashed = true;
}

const char *inv_kind_name(inv_kind kind)
{
    switch (kind) {
    case INV_FILE:
        return "file";
    case INV_DIRECTORY:
        return "directory";
    case INV_LABEL:
        return "label";
    case INV_DELETED:
        return "deleted";
    case INV_UNPACKED:
        return "unpacked";
    case INV_TEXT:
        return "text";
    case INV_BOOT_SECTOR:
        return "boot";
    case INV_FREE_SPACE:
        return "free";
    }
    return "?";
}

void inv_format_date(uint16_t date, uint16_t time, char out[20])
{
    if (date == 0 && time == 0) {
        snprintf(out, 20, "-");
        return;
    }
    snprintf(out, 20, "%04u-%02u-%02u %02u:%02u:%02u", (unsigned)(date >> 9) + 1980u,
             (unsigned)(date >> 5) & 15u, (unsigned)date & 31u, (unsigned)(time >> 11),
             (unsigned)(time >> 5) & 63u, ((unsigned)time & 31u) * 2u);
}

void inv_format_attributes(uint8_t attributes, char out[8])
{
    static const char letters[] = "RHSVDA";

    for (unsigned bit = 0; bit < 6; ++bit) {
        out[bit] = (attributes & (1u << bit)) ? letters[bit] : '-';
    }
    out[6] = (attributes & 0xC0u) ? '+' : '\0';
    out[7] = '\0';
}

static const char *disk_name(const inventory *inv, int disk)
{
    return (disk >= 0 && (size_t)disk < inv->disk_count) ? inv->disks[disk].folder : "-";
}

static void section(FILE *f, const char *title)
{
    fprintf(f, "\n== %s ==\n\n", title);
}

static int path_column(const inventory *inv, bool (*accept)(const inv_item *))
{
    size_t width = 4;

    for (size_t i = 0; i < inv->item_count; ++i) {
        const size_t length = strlen(inv->items[i].path);

        if (accept(&inv->items[i]) && length > width) {
            width = length;
        }
    }
    return (int)(width < MAX_PATH_COLUMN ? width : MAX_PATH_COLUMN);
}

static bool is_listed_file(const inv_item *item)
{
    return item->kind == INV_FILE || item->kind == INV_DIRECTORY || item->kind == INV_LABEL;
}

static bool is_program(const inv_item *item)
{
    return item->program;
}

static bool is_unpacked(const inv_item *item)
{
    return item->kind == INV_UNPACKED;
}

static bool is_text(const inv_item *item)
{
    return item->kind == INV_TEXT;
}

static bool is_deleted(const inv_item *item)
{
    return item->kind == INV_DELETED;
}

static void write_disks(FILE *f, const inventory *inv)
{
    section(f, "Disk images");
    for (size_t i = 0; i < inv->disk_count; ++i) {
        const inv_disk *d = &inv->disks[i];
        const v2_fat_layout *l = &d->layout;
        const v2_fat_stats *s = &d->stats;

        fprintf(f, "%s  %s\n", d->folder, v2_path_file_name(d->image_path));
        fprintf(f, "  disk number    %u (%s)\n", d->number,
                d->number_from_disk ? "from DISKNO.TXT" : "DISKNO.TXT missing, given by position");
        fprintf(f, "  image file     %llu bytes, CRC32 %08x, SHA-1 %s\n",
                (unsigned long long)d->file_size, (unsigned)d->crc32, d->sha1);
        if (d->sector_count > 0) {
            fprintf(
                f, "  container      %s, media %s, %u of %u tracks stored, %zu sectors of %u bytes",
                v2_image_container_name(d->container), v2_dim_media_name(d->media_type),
                d->tracks_present, d->track_count, d->sector_count, d->sector_size);
            if (d->trailing_bytes > 0) {
                fprintf(f, ", %zu trailing bytes ignored", d->trailing_bytes);
            }
            fputc('\n', f);
        }
        if (!d->readable) {
            fprintf(f, "  error          %s\n\n", d->error);
            continue;
        }
        if (d->layout_source == V2_FAT_LAYOUT_BOOT_SECTOR) {
            fprintf(f, "  boot sector    OEM string \"%s\", layout read from the BPB\n",
                    d->boot_oem);
        } else {
            fprintf(f, "  boot sector    no BPB (the sector holds other data), standard 2HD layout "
                       "used\n");
        }
        fprintf(f,
                "  file system    FAT%u, %u clusters of %u bytes, %u FATs of %u sectors, root "
                "directory of %u entries, data from sector %u\n",
                l->fat_bits, l->cluster_count, l->sector_size * l->sectors_per_cluster,
                l->fat_count, l->sectors_per_fat, l->root_entries, l->data_start);
        fprintf(f, "  contents       %u files (%llu bytes), %u %s, %u deleted entries", s->files,
                (unsigned long long)s->file_bytes, s->directories,
                s->directories == 1 ? "directory" : "directories", s->deleted);
        if (s->labels > 0) {
            fprintf(f, ", %u volume labels", s->labels);
        }
        fputc('\n', f);
        fprintf(f, "  free space     %u clusters (%llu bytes)\n", s->clusters_free,
                (unsigned long long)s->clusters_free * l->sector_size * l->sectors_per_cluster);
        if (s->clusters_lost == 0 && s->clusters_shared == 0 && s->clusters_bad == 0 &&
            s->broken_chains == 0 && d->scan_status == V2_FAT_OK) {
            fprintf(f, "  consistency    no lost, shared or bad cluster, no broken chain\n");
        } else {
            fprintf(f,
                    "  consistency    %u lost, %u shared, %u bad clusters, %u broken chains (%s)\n",
                    s->clusters_lost, s->clusters_shared, s->clusters_bad, s->broken_chains,
                    v2_fat_status_text(d->scan_status));
        }
        if (l->fat_count > 1) {
            if (s->fat_copy_mismatches == 0) {
                fprintf(f, "  FAT copies     identical\n");
            } else {
                fprintf(f,
                        "  FAT copies     differ on %u clusters; the first FAT is used, the "
                        "others only help recover deleted files\n",
                        s->fat_copy_mismatches);
            }
        }
        fputc('\n', f);
    }
}

static void write_file_table(FILE *f, const inventory *inv)
{
    const int width = path_column(inv, is_listed_file);

    fprintf(f, "%-6s %-*s %9s  %-19s  %-6s  %-8s  %-40s  %s\n", "disk", width, "path", "size",
            "date", "attr", "CRC32", "SHA-1", "content");
    for (size_t i = 0; i < inv->item_count; ++i) {
        const inv_item *it = &inv->items[i];
        char date[20];
        char attributes[8];
        char size[24];

        if (!is_listed_file(it)) {
            continue;
        }
        inv_format_date(it->date, it->time, date);
        inv_format_attributes(it->attributes, attributes);
        if (it->kind == INV_FILE) {
            snprintf(size, sizeof size, "%llu", (unsigned long long)it->size);
        } else {
            snprintf(size, sizeof size, "-");
        }
        if (it->hashed) {
            fprintf(f, "%-6s %-*s %9s  %-19s  %-6s  %08x  %-40s  %s\n", disk_name(inv, it->disk),
                    width, it->path, size, date, attributes, (unsigned)it->crc32, it->sha1,
                    it->content);
        } else {
            fprintf(f, "%-6s %-*s %9s  %-19s  %-6s  %-8s  %-40s  %s\n", disk_name(inv, it->disk),
                    width, it->path, size, date, attributes, "-", "-", it->content);
        }
    }
}

static void write_programs(FILE *f, const inventory *inv)
{
    const int width = path_column(inv, is_program);

    section(f, "Programs");
    fprintf(f, "Addresses are hexadecimal. A .X program is relocated to its load address; a .Z "
               "program\nruns at the address stored in its header.\n\n");
    for (size_t i = 0; i < inv->item_count; ++i) {
        const inv_item *it = &inv->items[i];
        const v2_exe_info *e = &it->exe;
        char format[16];

        if (!it->program) {
            continue;
        }
        snprintf(format, sizeof format, "%s%s", v2_exe_format_name(e->format),
                 it->kind == INV_UNPACKED ? " in A68" : "");
        fprintf(f, "%-6s %-*s %-9s ", disk_name(inv, it->disk), width, it->path, format);
        if (e->format == V2_EXE_X) {
            fprintf(f,
                    "base $%06x  entry +$%05x  text %6u  data %6u  bss %7u  relocations %u "
                    "(%u of 16 bits)  load mode %u\n",
                    (unsigned)e->base, (unsigned)(e->entry - e->base), (unsigned)e->text_size,
                    (unsigned)e->data_size, (unsigned)e->bss_size, (unsigned)e->reloc_count,
                    (unsigned)e->reloc_word_count, e->load_mode);
        } else {
            fprintf(f, "load $%06x  end  $%06x  text %6u  data %6u  bss %7u\n", (unsigned)e->base,
                    (unsigned)(e->base + e->text_size + e->data_size + e->bss_size),
                    (unsigned)e->text_size, (unsigned)e->data_size, (unsigned)e->bss_size);
        }
    }
}

static void write_packed(FILE *f, const inventory *inv)
{
    const int width = path_column(inv, is_unpacked);

    section(f, "Packed files (.A68, LZSS)");
    fprintf(f, "Sizes, CRC32 and SHA-1 are those of the unpacked data.\n\n");
    fprintf(f, "%-6s %-*s %7s  %8s  %-8s  %-40s  %s\n", "disk", width, "path", "packed", "unpacked",
            "CRC32", "SHA-1", "content");
    for (size_t i = 0; i < inv->item_count; ++i) {
        const inv_item *it = &inv->items[i];

        if (it->kind != INV_UNPACKED) {
            continue;
        }
        fprintf(f, "%-6s %-*s %7u  %8llu  %08x  %-40s  %s\n", disk_name(inv, it->disk), width,
                it->path, (unsigned)it->packed_size, (unsigned long long)it->size,
                (unsigned)it->crc32, it->sha1, it->content);
    }
}

static void write_texts(FILE *f, const inventory *inv)
{
    const int width = path_column(inv, is_text);

    section(f, "Text files (Shift-JIS, converted to UTF-8)");
    fprintf(f, "%-6s %-*s %6s  %s\n", "disk", width, "path", "lines", "UTF-8 copy");
    for (size_t i = 0; i < inv->item_count; ++i) {
        const inv_item *it = &inv->items[i];

        if (it->kind != INV_TEXT) {
            continue;
        }
        fprintf(f, "%-6s %-*s %6zu  %s\n", disk_name(inv, it->disk), width, it->path,
                it->text_lines, it->output[0] != '\0' ? it->output : "-");
    }
}

static void write_deleted_table(FILE *f, const inventory *inv)
{
    const int width = path_column(inv, is_deleted);

    fprintf(f, "%-6s %-*s %9s  %-19s  %-42s  %s\n", "disk", width, "path", "size", "date",
            "recovery", "content");
    for (size_t i = 0; i < inv->item_count; ++i) {
        const inv_item *it = &inv->items[i];
        char date[20];

        if (it->kind != INV_DELETED) {
            continue;
        }
        inv_format_date(it->date, it->time, date);
        fprintf(f, "%-6s %-*s %9llu  %-19s  %-42s  %s\n", disk_name(inv, it->disk), width, it->path,
                (unsigned long long)it->size, date, it->note, it->content);
    }
}

static void write_areas(FILE *f, const inventory *inv)
{
    section(f, "Disk areas");
    fprintf(f, "%-6s %-16s %9s  %-8s  %-40s  %s\n", "disk", "area", "size", "CRC32", "SHA-1",
            "content");
    for (size_t i = 0; i < inv->item_count; ++i) {
        const inv_item *it = &inv->items[i];

        if (it->kind != INV_BOOT_SECTOR && it->kind != INV_FREE_SPACE) {
            continue;
        }
        fprintf(f, "%-6s %-16s %9llu  %08x  %-40s  %s\n", disk_name(inv, it->disk), it->path,
                (unsigned long long)it->size, (unsigned)it->crc32, it->sha1, it->content);
    }
}

static void write_summary(FILE *f, const inventory *inv)
{
    unsigned totals[8] = {0};
    uint64_t bytes = 0;

    section(f, "Summary");
    fprintf(f, "%-6s %6s %6s %8s %7s %9s %6s  %s\n", "disk", "files", "dirs", "deleted", "packed",
            "programs", "texts", "file bytes");
    for (size_t i = 0; i < inv->disk_count; ++i) {
        const inv_disk *d = &inv->disks[i];

        fprintf(f, "%-6s %6u %6u %8u %7u %9u %6u  %llu%s\n", d->folder, d->stats.files,
                d->stats.directories, d->stats.deleted, d->packed, d->programs, d->texts,
                (unsigned long long)d->stats.file_bytes, d->readable ? "" : "  (unreadable)");
        totals[0] += d->stats.files;
        totals[1] += d->stats.directories;
        totals[2] += d->stats.deleted;
        totals[3] += d->packed;
        totals[4] += d->programs;
        totals[5] += d->texts;
        bytes += d->stats.file_bytes;
    }
    fprintf(f, "%-6s %6u %6u %8u %7u %9u %6u  %llu\n", "total", totals[0], totals[1], totals[2],
            totals[3], totals[4], totals[5], (unsigned long long)bytes);
}

static void write_warnings(FILE *f, const inventory *inv)
{
    section(f, "Warnings");
    if (inv->warning_count == 0) {
        fprintf(f, "none\n");
    }
    for (size_t i = 0; i < inv->warning_count; ++i) {
        fprintf(f, "%s\n", inv->warnings[i]);
    }
}

bool inventory_write_text(const inventory *inv, const char *path)
{
    FILE *f = v2_fs_open(path, "w");
    bool ok;

    if (f == NULL) {
        return false;
    }
    fprintf(f, "%s - disk inventory\n\n", V2_PROJECT_TITLE);
    fprintf(f, "tool     valis2_extract %s (%s build)\n", V2_VERSION_STRING, V2_BUILD_TYPE);
    fprintf(f, "run      %s (local time)\n", inv->started);
    fprintf(f, "output   %s\n", inv->output_dir[0] != '\0' ? inv->output_dir : "(listing only)");

    write_disks(f, inv);
    section(f, "Files");
    write_file_table(f, inv);
    write_programs(f, inv);
    write_packed(f, inv);
    write_texts(f, inv);
    section(f, "Deleted entries");
    write_deleted_table(f, inv);
    write_areas(f, inv);
    write_summary(f, inv);
    write_warnings(f, inv);

    ok = !ferror(f);
    if (fclose(f) != 0) {
        ok = false;
    }
    return ok;
}

/* Copies a string for a TSV field: tabs and line breaks become spaces. */
static const char *tsv_field(const char *text, char *buffer, size_t capacity)
{
    size_t n = 0;

    for (; text[n] != '\0' && n + 1 < capacity; ++n) {
        const char c = text[n];

        buffer[n] = (c == '\t' || c == '\n' || c == '\r') ? ' ' : c;
    }
    buffer[n] = '\0';
    return buffer;
}

bool inventory_write_tsv(const inventory *inv, const char *path)
{
    FILE *f = v2_fs_open(path, "w");
    bool ok;

    if (f == NULL) {
        return false;
    }
    fprintf(f, "disk\tkind\tpath\tsize\tdate\tattributes\tcrc32\tsha1\tcontent\tnote\toutput\n");
    for (size_t i = 0; i < inv->item_count; ++i) {
        const inv_item *it = &inv->items[i];
        char date[20] = "";
        char attributes[8] = "";
        char crc[12] = "";
        char field_path[INV_PATH_CAPACITY];
        char field_content[INV_TEXT_CAPACITY];
        char field_note[INV_NOTE_CAPACITY];
        char field_output[INV_OUTPUT_CAPACITY];

        if (it->has_entry) {
            inv_format_date(it->date, it->time, date);
            inv_format_attributes(it->attributes, attributes);
        }
        if (it->hashed) {
            snprintf(crc, sizeof crc, "%08x", (unsigned)it->crc32);
        }
        fprintf(f, "%s\t%s\t%s\t%llu\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n", disk_name(inv, it->disk),
                inv_kind_name(it->kind), tsv_field(it->path, field_path, sizeof field_path),
                (unsigned long long)it->size, date, attributes, crc, it->hashed ? it->sha1 : "",
                tsv_field(it->content, field_content, sizeof field_content),
                tsv_field(it->note, field_note, sizeof field_note),
                tsv_field(it->output, field_output, sizeof field_output));
    }
    ok = !ferror(f);
    if (fclose(f) != 0) {
        ok = false;
    }
    return ok;
}

void inventory_print_listing(const inventory *inv, FILE *out)
{
    write_file_table(out, inv);
    fprintf(out, "\nDeleted entries\n\n");
    write_deleted_table(out, inv);
}
