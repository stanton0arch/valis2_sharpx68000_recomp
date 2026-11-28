/*
 * Virtual floppy drives.
 */
#include "hle/fdd.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"
#include "base/log.h"

#define LOG_TAG "fdd"

enum { RECORD_SIZE = 4 + V2_FDD_SECTOR_SIZE };

static v2_game_disk *find_disk(v2_fdd *fdd, unsigned number)
{
    for (size_t i = 0; i < fdd->set->count; ++i) {
        v2_game_disk *disk = &fdd->set->disks[i];

        if (disk->number == number && disk->mounted) {
            return disk;
        }
    }
    return NULL;
}

static size_t disk_index(const v2_fdd *fdd, const v2_game_disk *disk)
{
    return (size_t)(disk - fdd->set->disks);
}

static void save_path(const v2_fdd *fdd, unsigned number, char *out, size_t capacity)
{
    char name[32];

    snprintf(name, sizeof name, "disk%u.sectors", number);
    v2_path_join(out, capacity, fdd->save_dir, name);
}

static void load_saved_sectors(v2_fdd *fdd, v2_game_disk *disk)
{
    char path[V2_PATH_CAPACITY];
    uint8_t *data = NULL;
    size_t size = 0;
    unsigned applied = 0;

    if (fdd->save_dir[0] == '\0') {
        return;
    }
    save_path(fdd, disk->number, path, sizeof path);
    if (!v2_fs_is_file(path)) {
        return;
    }
    if (!v2_fs_read_file(path, 4u * 1024u * 1024u, &data, &size)) {
        V2_LOGW(LOG_TAG, "cannot read %s: %s", path, strerror(errno));
        return;
    }
    for (size_t offset = 0; offset + RECORD_SIZE <= size; offset += RECORD_SIZE) {
        const uint32_t lba = v2_read_be32(data + offset);

        if (lba < V2_FDD_SECTORS && (size_t)(lba + 1) * V2_FDD_SECTOR_SIZE <= disk->image.size) {
            memcpy(disk->image.data + (size_t)lba * V2_FDD_SECTOR_SIZE, data + offset + 4,
                   V2_FDD_SECTOR_SIZE);
            fdd->written[disk_index(fdd, disk)][lba / 8] |= (uint8_t)(1u << (lba % 8));
            ++applied;
        }
    }
    free(data);
    V2_LOGI(LOG_TAG, "disk %u: %u saved sectors applied from %s", disk->number, applied, path);
}

/* Rewrites the save file of a disk with every sector written so far. */
static void store_saved_sectors(v2_fdd *fdd, v2_game_disk *disk)
{
    const size_t index = disk_index(fdd, disk);
    char path[V2_PATH_CAPACITY];
    uint8_t *buffer;
    size_t size = 0;

    if (fdd->save_dir[0] == '\0') {
        return;
    }
    buffer = malloc((size_t)V2_FDD_SECTORS * RECORD_SIZE);
    if (buffer == NULL) {
        return;
    }
    for (unsigned lba = 0; lba < V2_FDD_SECTORS; ++lba) {
        if (fdd->written[index][lba / 8] & (1u << (lba % 8))) {
            v2_write_be32(buffer + size, lba);
            memcpy(buffer + size + 4, disk->image.data + (size_t)lba * V2_FDD_SECTOR_SIZE,
                   V2_FDD_SECTOR_SIZE);
            size += RECORD_SIZE;
        }
    }
    save_path(fdd, disk->number, path, sizeof path);
    if (!v2_fs_make_dirs(fdd->save_dir) || !v2_fs_write_file(path, buffer, size)) {
        V2_LOGW(LOG_TAG, "cannot write %s: %s", path, strerror(errno));
    } else {
        V2_LOGI(LOG_TAG, "disk %u: %zu written sectors kept in %s", disk->number,
                size / RECORD_SIZE, path);
    }
    free(buffer);
}

void v2_fdd_init(v2_fdd *fdd, v2_disk_set *set, const char *save_dir)
{
    memset(fdd, 0, sizeof *fdd);
    fdd->set = set;
    snprintf(fdd->save_dir, sizeof fdd->save_dir, "%s", save_dir != NULL ? save_dir : "");
    for (size_t i = 0; i < set->count; ++i) {
        if (set->disks[i].mounted) {
            load_saved_sectors(fdd, &set->disks[i]);
        }
    }
    v2_fdd_insert(fdd, 0, 1);
    v2_fdd_insert(fdd, 1, 2);
}

unsigned v2_fdd_disk(const v2_fdd *fdd, unsigned drive)
{
    return drive < V2_FDD_DRIVES ? fdd->drive[drive].disk : 0;
}

void v2_fdd_insert(v2_fdd *fdd, unsigned drive, unsigned disk)
{
    if (drive >= V2_FDD_DRIVES) {
        return;
    }
    if (disk != 0 && find_disk(fdd, disk) == NULL) {
        V2_LOGW(LOG_TAG, "drive %u: disk %u is not available, the drive stays empty", drive, disk);
        disk = 0;
    }
    fdd->drive[drive].disk = disk;
    fdd->drive[drive].empty_checks = 0;
    fdd->drive[drive].next_disk = 0;
    if (disk != 0) {
        V2_LOGI(LOG_TAG, "drive %u: disk %u", drive, disk);
    } else {
        V2_LOGI(LOG_TAG, "drive %u: empty", drive);
    }
}

const v2_fat_volume *v2_fdd_volume(const v2_fdd *fdd, unsigned drive)
{
    v2_game_disk *disk;

    if (drive >= V2_FDD_DRIVES || fdd->drive[drive].disk == 0) {
        return NULL;
    }
    disk = find_disk((v2_fdd *)fdd, fdd->drive[drive].disk);
    return disk != NULL ? &disk->volume : NULL;
}

static v2_game_disk *disk_in(v2_fdd *fdd, unsigned drive)
{
    if (drive >= V2_FDD_DRIVES || fdd->drive[drive].disk == 0) {
        return NULL;
    }
    return find_disk(fdd, fdd->drive[drive].disk);
}

bool v2_fdd_read(v2_fdd *fdd, unsigned drive, unsigned lba, unsigned count, uint8_t *out)
{
    v2_game_disk *disk = disk_in(fdd, drive);

    if (disk == NULL || (size_t)(lba + count) * V2_FDD_SECTOR_SIZE > disk->image.size) {
        return false;
    }
    memcpy(out, disk->image.data + (size_t)lba * V2_FDD_SECTOR_SIZE,
           (size_t)count * V2_FDD_SECTOR_SIZE);
    fdd->sectors_read += count;
    return true;
}

bool v2_fdd_write(v2_fdd *fdd, unsigned drive, unsigned lba, unsigned count, const uint8_t *data)
{
    v2_game_disk *disk = disk_in(fdd, drive);
    size_t index;

    if (disk == NULL || (size_t)(lba + count) * V2_FDD_SECTOR_SIZE > disk->image.size) {
        return false;
    }
    index = disk_index(fdd, disk);
    memcpy(disk->image.data + (size_t)lba * V2_FDD_SECTOR_SIZE, data,
           (size_t)count * V2_FDD_SECTOR_SIZE);
    for (unsigned i = 0; i < count; ++i) {
        fdd->written[index][(lba + i) / 8] |= (uint8_t)(1u << ((lba + i) % 8));
    }
    fdd->sectors_written += count;
    V2_LOGI(LOG_TAG, "drive %u, disk %u: %u sector(s) written at %u", drive, disk->number, count,
            lba);
    store_saved_sectors(fdd, disk);
    return true;
}

void v2_fdd_eject(v2_fdd *fdd, unsigned drive, unsigned wanted)
{
    v2_fdd_drive *d;
    unsigned next = wanted;

    if (drive >= V2_FDD_DRIVES) {
        return;
    }
    d = &fdd->drive[drive];
    ++fdd->ejects;
    if (next == 0 || find_disk(fdd, next) == NULL) {
        /* Next disk in turn, skipping the one in the other drive. */
        const unsigned other = fdd->drive[drive ^ 1u].disk;
        unsigned candidate = d->disk;

        next = 0;
        for (size_t tries = 0; tries <= fdd->set->count + 1; ++tries) {
            candidate = candidate % (unsigned)(fdd->set->count > 0 ? fdd->set->count : 1) + 1;
            if (candidate != other && find_disk(fdd, candidate) != NULL) {
                next = candidate;
                break;
            }
        }
    }
    V2_LOGI(LOG_TAG, "drive %u: disk %u ejected, disk %u %s", drive, d->disk, next,
            wanted != 0 && next == wanted ? "requested by the game comes next"
                                          : "comes next (in turn)");
    d->disk = 0;
    d->next_disk = next;
    d->empty_checks = 1;
}

uint64_t v2_fdd_access(v2_fdd *fdd, unsigned drive, size_t sectors, uint64_t now)
{
    uint64_t end;

    if (fdd->instant || drive >= V2_FDD_DRIVES) {
        return now;
    }
    end = now + V2_FDD_COMMAND_CYCLES + (uint64_t)sectors * V2_FDD_SECTOR_CYCLES;
    fdd->busy_cycles += end - now;
    ++fdd->commands;
    return end;
}

unsigned v2_fdd_status(v2_fdd *fdd, unsigned drive)
{
    v2_fdd_drive *d;

    if (drive >= V2_FDD_DRIVES) {
        return V2_FDD_STATUS_NOT_READY;
    }
    d = &fdd->drive[drive];
    if (d->disk == 0 && d->empty_checks > 0) {
        --d->empty_checks;
        if (d->empty_checks == 0 && d->next_disk != 0) {
            const unsigned next = d->next_disk;

            /* Report the empty drive now; the disk is in for the next check. */
            d->next_disk = 0;
            d->disk = next;
            V2_LOGI(LOG_TAG, "drive %u: disk %u inserted", drive, next);
        }
        return V2_FDD_STATUS_NOT_READY | (d->eject_inhibit ? V2_FDD_STATUS_EJECT_INHIBIT : 0);
    }
    if (d->disk == 0) {
        return V2_FDD_STATUS_NOT_READY;
    }
    return V2_FDD_STATUS_INSERTED | (d->eject_inhibit ? V2_FDD_STATUS_EJECT_INHIBIT : 0);
}
