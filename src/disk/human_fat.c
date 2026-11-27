/*
 * Human68k FAT file system (read-only).
 */
#include "disk/human_fat.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"

enum { BPB_END = 0x1E, FAT12_LIMIT = 4085 };

static bool is_power_of_two(unsigned value)
{
    return value != 0 && (value & (value - 1)) == 0;
}

/* Fills the derived fields; false when the values cannot describe a volume. */
static bool derive_layout(v2_fat_layout *l)
{
    unsigned long long fat_entries;

    l->root_start = l->reserved_sectors + l->fat_count * l->sectors_per_fat;
    l->root_sectors = (l->root_entries * V2_FAT_DIRENT_SIZE + l->sector_size - 1) / l->sector_size;
    l->data_start = l->root_start + l->root_sectors;
    if (l->data_start >= l->total_sectors) {
        return false;
    }
    l->cluster_count = (l->total_sectors - l->data_start) / l->sectors_per_cluster;
    if (l->cluster_count == 0) {
        return false;
    }
    l->fat_bits = (l->cluster_count < FAT12_LIMIT) ? 12 : 16;
    fat_entries = (unsigned long long)l->sectors_per_fat * l->sector_size * 8u / l->fat_bits;
    return fat_entries >= (unsigned long long)l->cluster_count + 2u;
}

bool v2_fat_parse_bpb(const uint8_t *boot, size_t size, v2_fat_layout *layout)
{
    v2_fat_layout l;

    /* Human68k boot sectors start with a branch over the OEM string and the BPB. */
    if (size < BPB_END || boot[0] != 0x60) {
        return false;
    }
    memset(&l, 0, sizeof l);
    l.sector_size = v2_read_be16(boot + 0x12);
    l.sectors_per_cluster = boot[0x14];
    l.fat_count = boot[0x15];
    l.reserved_sectors = v2_read_be16(boot + 0x16);
    l.root_entries = v2_read_be16(boot + 0x18);
    l.total_sectors = v2_read_be16(boot + 0x1A);
    l.media = boot[0x1C];
    l.sectors_per_fat = boot[0x1D];

    if (!is_power_of_two(l.sector_size) || l.sector_size < 128 || l.sector_size > 4096 ||
        !is_power_of_two(l.sectors_per_cluster) || l.sectors_per_cluster > 128 || l.fat_count < 1 ||
        l.fat_count > 4 || l.reserved_sectors < 1 || l.root_entries == 0 ||
        l.sectors_per_fat == 0 || l.media < 0xF0) {
        return false;
    }
    if (!derive_layout(&l)) {
        return false;
    }
    *layout = l;
    return true;
}

void v2_fat_default_layout(v2_fat_layout *layout)
{
    memset(layout, 0, sizeof *layout);
    layout->sector_size = 1024;
    layout->sectors_per_cluster = 1;
    layout->fat_count = 2;
    layout->reserved_sectors = 1;
    layout->root_entries = 192;
    layout->total_sectors = 1232;
    layout->media = 0xFE;
    layout->sectors_per_fat = 2;
    derive_layout(layout);
}

static bool layout_fits(const v2_fat_layout *l, size_t size)
{
    return (unsigned long long)l->total_sectors * l->sector_size <= size;
}

/* The first FAT entries hold the media descriptor followed by 0xFF bytes. */
static bool fat_signature_matches(const uint8_t *data, const v2_fat_layout *l)
{
    const uint8_t *fat = data + (size_t)l->reserved_sectors * l->sector_size;

    return fat[0] == l->media && fat[1] == 0xFF && fat[2] == 0xFF;
}

v2_fat_status v2_fat_mount(v2_fat_volume *volume, const uint8_t *data, size_t size)
{
    v2_fat_layout layout;

    memset(volume, 0, sizeof *volume);
    if (v2_fat_parse_bpb(data, size, &layout) && layout_fits(&layout, size)) {
        volume->source = V2_FAT_LAYOUT_BOOT_SECTOR;
    } else {
        v2_fat_default_layout(&layout);
        if (!layout_fits(&layout, size) || !fat_signature_matches(data, &layout)) {
            return V2_FAT_NO_FILESYSTEM;
        }
        volume->source = V2_FAT_LAYOUT_DEFAULT_2HD;
    }
    volume->data = data;
    volume->size = size;
    volume->layout = layout;
    volume->cluster_size = layout.sectors_per_cluster * layout.sector_size;
    return V2_FAT_OK;
}

unsigned v2_fat_get(const v2_fat_volume *volume, unsigned copy, unsigned cluster)
{
    const v2_fat_layout *l = &volume->layout;
    const uint8_t *fat;

    if (copy >= l->fat_count || cluster >= l->cluster_count + 2) {
        return 0;
    }
    fat = volume->data + (size_t)(l->reserved_sectors + copy * l->sectors_per_fat) * l->sector_size;
    if (l->fat_bits == 12) {
        const unsigned value = v2_read_le16(fat + cluster + cluster / 2);

        return (cluster & 1u) ? value >> 4 : value & 0xFFFu;
    }
    return v2_read_le16(fat + 2 * (size_t)cluster);
}

bool v2_fat_is_data_cluster(const v2_fat_volume *volume, unsigned value)
{
    return value >= 2 && value < volume->layout.cluster_count + 2;
}

bool v2_fat_is_end(const v2_fat_volume *volume, unsigned value)
{
    return value >= ((volume->layout.fat_bits == 12) ? 0xFF8u : 0xFFF8u);
}

bool v2_fat_is_bad(const v2_fat_volume *volume, unsigned value)
{
    return value == ((volume->layout.fat_bits == 12) ? 0xFF7u : 0xFFF7u);
}

const uint8_t *v2_fat_cluster_data(const v2_fat_volume *volume, unsigned cluster)
{
    const v2_fat_layout *l = &volume->layout;

    if (!v2_fat_is_data_cluster(volume, cluster)) {
        return NULL;
    }
    return volume->data + ((size_t)l->data_start + (size_t)(cluster - 2) * l->sectors_per_cluster) *
                              l->sector_size;
}

v2_fat_status v2_fat_chain(const v2_fat_volume *volume, unsigned copy, unsigned first,
                           unsigned *clusters, size_t capacity, size_t *count)
{
    unsigned cluster = first;

    *count = 0;
    if (first == 0) {
        return V2_FAT_OK;
    }
    for (;;) {
        unsigned next;

        if (!v2_fat_is_data_cluster(volume, cluster)) {
            return V2_FAT_CHAIN_BROKEN;
        }
        /* A chain without loop never holds more than cluster_count clusters. */
        if (*count >= capacity) {
            return V2_FAT_CHAIN_LOOP;
        }
        clusters[(*count)++] = cluster;
        next = v2_fat_get(volume, copy, cluster);
        if (v2_fat_is_end(volume, next)) {
            return V2_FAT_OK;
        }
        cluster = next;
    }
}

static unsigned *alloc_chain(const v2_fat_volume *volume, size_t *capacity)
{
    *capacity = (size_t)volume->layout.cluster_count + 1;
    return malloc(*capacity * sizeof(unsigned));
}

/* Copies up to limit bytes of the listed clusters into a malloc'ed buffer (never NULL on success).
 */
static v2_fat_status gather(const v2_fat_volume *volume, const unsigned *clusters, size_t count,
                            size_t limit, uint8_t **data, size_t *size)
{
    const size_t cluster_size = volume->cluster_size;
    size_t total = count * cluster_size;
    uint8_t *buffer;

    if (total > limit) {
        total = limit;
    }
    buffer = malloc(total > 0 ? total : 1);
    if (buffer == NULL) {
        return V2_FAT_NO_MEMORY;
    }
    for (size_t i = 0, done = 0; i < count && done < total; ++i) {
        const size_t take = (total - done < cluster_size) ? total - done : cluster_size;

        memcpy(buffer + done, v2_fat_cluster_data(volume, clusters[i]), take);
        done += take;
    }
    *data = buffer;
    *size = total;
    return V2_FAT_OK;
}

v2_fat_status v2_fat_read(const v2_fat_volume *volume, const v2_fat_dirent *entry, uint8_t **data,
                          size_t *size)
{
    const bool is_dir = (entry->attributes & V2_FAT_ATTR_DIRECTORY) != 0;
    const size_t cluster_size = volume->cluster_size;
    size_t capacity;
    size_t count;
    unsigned *clusters = alloc_chain(volume, &capacity);
    v2_fat_status status;
    size_t have;
    size_t want;

    *data = NULL;
    *size = 0;
    if (clusters == NULL) {
        return V2_FAT_NO_MEMORY;
    }
    status = v2_fat_chain(volume, 0, entry->first_cluster, clusters, capacity, &count);
    have = count * cluster_size;
    want = is_dir ? have : entry->size;
    if (status == V2_FAT_OK && !is_dir) {
        const size_t needed = (want + cluster_size - 1) / cluster_size;

        if (count < needed) {
            status = V2_FAT_CHAIN_SHORT;
        } else if (count > needed) {
            status = V2_FAT_CHAIN_LONG;
        }
    }
    if (gather(volume, clusters, count, want < have ? want : have, data, size) != V2_FAT_OK) {
        status = V2_FAT_NO_MEMORY;
    }
    free(clusters);
    return status;
}

/* Decodes a 32-byte directory entry. */
static void parse_dirent(const uint8_t *raw, v2_fat_dirent *out)
{
    size_t n = 0;
    size_t length = 8;

    memset(out, 0, sizeof *out);
    memcpy(out->raw, raw, V2_FAT_DIRENT_SIZE);

    while (length > 0 && raw[length - 1] == ' ') {
        --length;
    }
    for (size_t i = 0; i < length; ++i) {
        out->name[n++] = (char)raw[i];
    }
    /* Bytes 12-21: continuation of the name (Human68k), zero-padded. */
    for (size_t i = 12; i < 22 && raw[i] != 0; ++i) {
        out->name[n++] = (char)raw[i];
    }
    while (n > 0 && out->name[n - 1] == ' ') {
        --n;
    }
    if (n > 0 && raw[0] == 0x05) {
        out->name[0] = (char)V2_FAT_DELETED_MARK; /* escaped Shift-JIS lead byte */
    }
    length = 3;
    while (length > 0 && raw[8 + length - 1] == ' ') {
        --length;
    }
    if (length > 0) {
        out->name[n++] = '.';
        for (size_t i = 0; i < length; ++i) {
            out->name[n++] = (char)raw[8 + i];
        }
    }
    out->name[n] = '\0';

    out->attributes = raw[11];
    out->time = v2_read_le16(raw + 22);
    out->date = v2_read_le16(raw + 24);
    out->first_cluster = v2_read_le16(raw + 26);
    out->size = v2_read_le32(raw + 28);
    out->deleted = raw[0] == V2_FAT_DELETED_MARK;
}

typedef struct walk_state {
    const v2_fat_volume *volume;
    v2_fat_visitor visit;
    void *context;
    v2_fat_status status; /* first problem met */
    bool stopped;
} walk_state;

static void note_status(walk_state *s, v2_fat_status status)
{
    if (s->status == V2_FAT_OK) {
        s->status = status;
    }
}

static void walk_subdirectory(walk_state *s, const v2_fat_dirent *dir, const char *parent,
                              unsigned depth);

static void walk_entries(walk_state *s, const uint8_t *entries, size_t size, const char *parent,
                         unsigned depth)
{
    for (size_t offset = 0; offset + V2_FAT_DIRENT_SIZE <= size && !s->stopped;
         offset += V2_FAT_DIRENT_SIZE) {
        const uint8_t *raw = entries + offset;
        v2_fat_dirent entry;

        if (raw[0] == 0x00) {
            break; /* end of the directory */
        }
        parse_dirent(raw, &entry);
        if (!entry.deleted && (strcmp(entry.name, ".") == 0 || strcmp(entry.name, "..") == 0)) {
            continue;
        }
        if (!s->visit(s->context, &entry, parent)) {
            s->stopped = true;
            break;
        }
        if (!entry.deleted && (entry.attributes & V2_FAT_ATTR_DIRECTORY) != 0 &&
            (entry.attributes & V2_FAT_ATTR_VOLUME) == 0) {
            walk_subdirectory(s, &entry, parent, depth + 1);
        }
    }
}

static void walk_subdirectory(walk_state *s, const v2_fat_dirent *dir, const char *parent,
                              unsigned depth)
{
    char path[V2_FAT_PATH_CAPACITY];
    uint8_t *data;
    size_t size;
    v2_fat_status status;
    int length;

    if (depth > V2_FAT_MAX_DEPTH) {
        note_status(s, V2_FAT_TOO_DEEP);
        return;
    }
    length = snprintf(path, sizeof path, "%s%s%s", parent, parent[0] != '\0' ? "/" : "", dir->name);
    if (length < 0 || (size_t)length >= sizeof path) {
        note_status(s, V2_FAT_TOO_DEEP);
        return;
    }
    status = v2_fat_read(s->volume, dir, &data, &size);
    if (status != V2_FAT_OK) {
        note_status(s, status);
    }
    if (data != NULL) {
        walk_entries(s, data, size, path, depth);
        free(data);
    }
}

v2_fat_status v2_fat_walk(const v2_fat_volume *volume, v2_fat_visitor visit, void *context)
{
    const v2_fat_layout *l = &volume->layout;
    walk_state s;

    s.volume = volume;
    s.visit = visit;
    s.context = context;
    s.status = V2_FAT_OK;
    s.stopped = false;
    walk_entries(&s, volume->data + (size_t)l->root_start * l->sector_size,
                 (size_t)l->root_entries * V2_FAT_DIRENT_SIZE, "", 0);
    return s.status;
}

typedef struct scan_state {
    const v2_fat_volume *volume;
    v2_fat_stats *stats;
    uint8_t *owners; /* number of entries using each cluster, saturating */
    unsigned *clusters;
    size_t capacity;
} scan_state;

static bool scan_visit(void *context, const v2_fat_dirent *entry, const char *parent)
{
    scan_state *s = context;
    const bool is_dir = (entry->attributes & V2_FAT_ATTR_DIRECTORY) != 0;
    v2_fat_status status;
    size_t count;

    (void)parent;
    if (entry->deleted) {
        ++s->stats->deleted;
        return true;
    }
    if ((entry->attributes & V2_FAT_ATTR_VOLUME) != 0) {
        ++s->stats->labels;
        return true;
    }
    if (is_dir) {
        ++s->stats->directories;
    } else {
        ++s->stats->files;
        s->stats->file_bytes += entry->size;
    }
    status = v2_fat_chain(s->volume, 0, entry->first_cluster, s->clusters, s->capacity, &count);
    if (status == V2_FAT_OK) {
        const size_t needed =
            ((size_t)entry->size + s->volume->cluster_size - 1) / s->volume->cluster_size;

        if (is_dir ? count == 0 : count != needed) {
            status = V2_FAT_CHAIN_BROKEN;
        }
    }
    if (status != V2_FAT_OK) {
        ++s->stats->broken_chains;
    }
    for (size_t i = 0; i < count; ++i) {
        if (s->owners[s->clusters[i]] < UINT8_MAX) {
            ++s->owners[s->clusters[i]];
        }
    }
    return true;
}

v2_fat_status v2_fat_scan(const v2_fat_volume *volume, v2_fat_stats *stats)
{
    const v2_fat_layout *l = &volume->layout;
    scan_state s;
    v2_fat_status status;

    memset(stats, 0, sizeof *stats);
    s.volume = volume;
    s.stats = stats;
    s.owners = calloc((size_t)l->cluster_count + 2, 1);
    s.clusters = alloc_chain(volume, &s.capacity);
    if (s.owners == NULL || s.clusters == NULL) {
        free(s.owners);
        free(s.clusters);
        return V2_FAT_NO_MEMORY;
    }
    status = v2_fat_walk(volume, scan_visit, &s);

    for (unsigned cluster = 2; cluster < l->cluster_count + 2; ++cluster) {
        const unsigned value = v2_fat_get(volume, 0, cluster);

        if (value == 0) {
            ++stats->clusters_free;
        } else if (v2_fat_is_bad(volume, value)) {
            ++stats->clusters_bad;
        } else {
            ++stats->clusters_allocated;
            if (s.owners[cluster] == 0) {
                ++stats->clusters_lost;
            }
        }
        if (s.owners[cluster] > 1) {
            ++stats->clusters_shared;
        }
        for (unsigned copy = 1; copy < l->fat_count; ++copy) {
            if (v2_fat_get(volume, copy, cluster) != value) {
                ++stats->fat_copy_mismatches;
                break;
            }
        }
    }
    free(s.owners);
    free(s.clusters);
    return status;
}

static bool all_free(const v2_fat_volume *volume, const unsigned *clusters, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        if (v2_fat_get(volume, 0, clusters[i]) != 0) {
            return false;
        }
    }
    return true;
}

v2_fat_status v2_fat_recover(const v2_fat_volume *volume, const v2_fat_dirent *entry,
                             uint8_t **data, size_t *size, v2_fat_recovery *how)
{
    const size_t cluster_size = volume->cluster_size;
    const size_t needed = ((size_t)entry->size + cluster_size - 1) / cluster_size;
    const unsigned first = entry->first_cluster;
    size_t capacity;
    size_t count = 0;
    unsigned *clusters;
    v2_fat_status status = V2_FAT_OK;

    *data = NULL;
    *size = 0;
    *how = V2_FAT_RECOVERY_LOST;
    if (entry->size == 0 || (entry->attributes & V2_FAT_ATTR_DIRECTORY) != 0) {
        *how = V2_FAT_RECOVERY_EMPTY;
        return V2_FAT_OK;
    }
    if (!v2_fat_is_data_cluster(volume, first) || v2_fat_get(volume, 0, first) != 0) {
        return V2_FAT_OK; /* lost */
    }
    clusters = alloc_chain(volume, &capacity);
    if (clusters == NULL) {
        return V2_FAT_NO_MEMORY;
    }
    /* A FAT copy that was not updated on deletion may still hold the chain. */
    for (unsigned copy = 1; copy < volume->layout.fat_count; ++copy) {
        if (v2_fat_chain(volume, copy, first, clusters, capacity, &count) == V2_FAT_OK &&
            count == needed && all_free(volume, clusters, count)) {
            *how = V2_FAT_RECOVERY_BACKUP_CHAIN;
            break;
        }
    }
    /* Otherwise assume the file was written contiguously, as long as the clusters are free. */
    if (*how == V2_FAT_RECOVERY_LOST) {
        count = 0;
        while (count < needed && v2_fat_is_data_cluster(volume, first + (unsigned)count) &&
               v2_fat_get(volume, 0, first + (unsigned)count) == 0) {
            clusters[count] = first + (unsigned)count;
            ++count;
        }
        *how = (count == needed) ? V2_FAT_RECOVERY_CONTIGUOUS : V2_FAT_RECOVERY_PARTIAL;
    }
    status = gather(volume, clusters, count, entry->size, data, size);
    free(clusters);
    return status;
}

size_t v2_fat_free_clusters(const v2_fat_volume *volume, unsigned *clusters, size_t capacity)
{
    size_t count = 0;

    for (unsigned cluster = 2; cluster < volume->layout.cluster_count + 2; ++cluster) {
        if (v2_fat_get(volume, 0, cluster) == 0) {
            if (count < capacity) {
                clusters[count] = cluster;
            }
            ++count;
        }
    }
    return count;
}

const char *v2_fat_status_text(v2_fat_status status)
{
    switch (status) {
    case V2_FAT_OK:
        return "ok";
    case V2_FAT_NO_FILESYSTEM:
        return "no Human68k FAT file system found";
    case V2_FAT_CHAIN_LOOP:
        return "cluster chain loops";
    case V2_FAT_CHAIN_BROKEN:
        return "cluster chain is broken";
    case V2_FAT_CHAIN_SHORT:
        return "cluster chain is shorter than the file";
    case V2_FAT_CHAIN_LONG:
        return "cluster chain is longer than the file";
    case V2_FAT_TOO_DEEP:
        return "directories are nested too deeply";
    case V2_FAT_NO_MEMORY:
        return "out of memory";
    }
    return "unknown error";
}

const char *v2_fat_recovery_text(v2_fat_recovery how)
{
    switch (how) {
    case V2_FAT_RECOVERY_EMPTY:
        return "empty";
    case V2_FAT_RECOVERY_BACKUP_CHAIN:
        return "intact (chain from the backup FAT)";
    case V2_FAT_RECOVERY_CONTIGUOUS:
        return "assumed contiguous (clusters still free)";
    case V2_FAT_RECOVERY_PARTIAL:
        return "partial (later clusters reused)";
    case V2_FAT_RECOVERY_LOST:
        return "lost (first cluster reused)";
    }
    return "unknown";
}
