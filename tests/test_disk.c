/*
 * Tests of src/disk: DIM/XDF containers and the Human68k FAT file system, on
 * images built in memory.
 */
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"
#include "disk/disk_image.h"
#include "disk/disk_set.h"
#include "disk/human_fat.h"
#include "game/save.h"
#include "test.h"

enum { SECTOR = 1024, SECTORS = 1232, FAT_START = 1, FAT_SECTORS = 2, ROOT = 5, DATA = 11 };

/* 1989-12-01 10:20:30 in MS-DOS format. */
#define TEST_DATE ((uint16_t)((1989 - 1980) << 9 | 12 << 5 | 1))
#define TEST_TIME ((uint16_t)(10 << 11 | 20 << 5 | 15))

static void set_fat(uint8_t *image, unsigned copy, unsigned cluster, unsigned value)
{
    uint8_t *fat = image + (size_t)(FAT_START + copy * FAT_SECTORS) * SECTOR;
    const size_t offset = cluster + cluster / 2;

    if (cluster & 1u) {
        fat[offset] = (uint8_t)((fat[offset] & 0x0Fu) | (value & 0x0Fu) << 4);
        fat[offset + 1] = (uint8_t)(value >> 4);
    } else {
        fat[offset] = (uint8_t)value;
        fat[offset + 1] = (uint8_t)((fat[offset + 1] & 0xF0u) | (value >> 8 & 0x0Fu));
    }
}

static void set_both(uint8_t *image, unsigned cluster, unsigned value)
{
    set_fat(image, 0, cluster, value);
    set_fat(image, 1, cluster, value);
}

static uint8_t *cluster_at(uint8_t *image, unsigned cluster)
{
    return image + (size_t)(DATA + cluster - 2) * SECTOR;
}

static void put_entry(uint8_t *raw, const char *name, const char *ext, const char *more,
                      uint8_t attributes, uint16_t cluster, uint32_t size)
{
    memset(raw, 0, V2_FAT_DIRENT_SIZE);
    memset(raw, ' ', 11);
    memcpy(raw, name, strlen(name));
    memcpy(raw + 8, ext, strlen(ext));
    if (more != NULL) {
        memcpy(raw + 12, more, strlen(more));
    }
    raw[11] = attributes;
    v2_write_le16(raw + 22, TEST_TIME);
    v2_write_le16(raw + 24, TEST_DATE);
    v2_write_le16(raw + 26, cluster);
    v2_write_le32(raw + 28, size);
}

static uint8_t *build_volume(void)
{
    uint8_t *image = calloc(SECTORS, SECTOR);
    uint8_t *boot = image;
    uint8_t *root;
    uint8_t *sub;

    if (image == NULL) {
        return NULL;
    }
    root = image + (size_t)ROOT * SECTOR;
    boot[0] = 0x60;
    boot[1] = 0x1C;
    memcpy(boot + 2, "TEST OEM 1.00   ", 16);
    v2_write_be16(boot + 0x12, SECTOR);
    boot[0x14] = 1;
    boot[0x15] = 2;
    v2_write_be16(boot + 0x16, 1);
    v2_write_be16(boot + 0x18, 192);
    v2_write_be16(boot + 0x1A, SECTORS);
    boot[0x1C] = 0xFE;
    boot[0x1D] = FAT_SECTORS;
    for (unsigned copy = 0; copy < 2; ++copy) {
        uint8_t *fat = image + (size_t)(FAT_START + copy * FAT_SECTORS) * SECTOR;

        fat[0] = 0xFE;
        fat[1] = 0xFF;
        fat[2] = 0xFF;
    }

    /* HELLO.TXT: 2500 bytes in clusters 2-4. */
    put_entry(root + 0 * 32, "HELLO", "TXT", NULL, 0x20, 2, 2500);
    set_both(image, 2, 3);
    set_both(image, 3, 4);
    set_both(image, 4, 0xFFF);
    for (size_t i = 0; i < 3 * SECTOR; ++i) {
        cluster_at(image, 2)[i] = (uint8_t)(i % 251u);
    }
    /* FRAG.BIN: 1500 bytes in cluster 10, then cluster 5. */
    put_entry(root + 1 * 32, "FRAG", "BIN", NULL, 0x20, 10, 1500);
    set_both(image, 10, 5);
    set_both(image, 5, 0xFFF);
    memset(cluster_at(image, 10), 0xA0, SECTOR);
    memset(cluster_at(image, 5), 0xA5, SECTOR);
    /* SUB: directory in cluster 6, holding a file with a long name and a deleted entry. */
    put_entry(root + 2 * 32, "SUB", "", NULL, 0x10, 6, 0);
    set_both(image, 6, 0xFFF);
    sub = cluster_at(image, 6);
    put_entry(sub + 0 * 32, ".", "", NULL, 0x10, 6, 0);
    put_entry(sub + 1 * 32, "..", "", NULL, 0x10, 0, 0);
    put_entry(sub + 2 * 32, "LONGNAME", "DAT", "0123456789", 0x20, 7, 10);
    set_both(image, 7, 0xFFF);
    memcpy(cluster_at(image, 7), "long file!", 10);
    put_entry(sub + 3 * 32, "\xE5OLD", "TMP", NULL, 0x20, 0, 0);
    /* Deleted, chain still in the second FAT: clusters 20-21. */
    put_entry(root + 3 * 32,
              "\xE5"
              "ELETED",
              "BIN", NULL, 0x20, 20, 2048);
    set_fat(image, 1, 20, 21);
    set_fat(image, 1, 21, 0xFFF);
    memset(cluster_at(image, 20), 'D', 2 * SECTOR);
    /* Deleted, contiguous free clusters 30-32. */
    put_entry(root + 4 * 32,
              "\xE5"
              "ONTIG",
              "BIN", NULL, 0x20, 30, 3000);
    /* Deleted, first cluster reused by HELLO.TXT. */
    put_entry(root + 5 * 32,
              "\xE5"
              "OST",
              "BIN", NULL, 0x20, 3, 100);
    /* Deleted, second cluster reused by BLOCK.BIN. */
    put_entry(root + 6 * 32,
              "\xE5"
              "ART",
              "BIN", NULL, 0x20, 40, 3072);
    put_entry(root + 7 * 32, "BLOCK", "BIN", NULL, 0x20, 41, 1024);
    set_both(image, 41, 0xFFF);
    /* Live name whose first byte, 0xE5, is stored escaped as 0x05. */
    put_entry(root + 8 * 32, "\x05\x82KANA", "TXT", NULL, 0x20, 0, 0);
    put_entry(root + 9 * 32, "VOLUME", "", NULL, 0x08, 0, 0);
    /* root + 10 * 32 stays zero: end of the directory; what follows is ignored. */
    put_entry(root + 11 * 32, "IGNORED", "BIN", NULL, 0x20, 0, 0);
    return image;
}

typedef struct visit_log {
    char names[16][V2_FAT_NAME_CAPACITY];
    char parents[16][V2_FAT_PATH_CAPACITY];
    bool deleted[16];
    v2_fat_dirent entries[16];
    int count;
} visit_log;

static bool record_visit(void *context, const v2_fat_dirent *entry, const char *parent)
{
    visit_log *log = context;

    if (log->count < 16) {
        strcpy(log->names[log->count], entry->name);
        strcpy(log->parents[log->count], parent);
        log->deleted[log->count] = entry->deleted;
        log->entries[log->count] = *entry;
    }
    ++log->count;
    return true;
}

static int find_visit(const visit_log *log, const char *name)
{
    for (int i = 0; i < log->count && i < 16; ++i) {
        if (strcmp(log->names[i], name) == 0) {
            return i;
        }
    }
    return -1;
}

static void test_fat_volume(void)
{
    uint8_t *image = build_volume();
    v2_fat_volume volume;
    v2_fat_stats stats;
    visit_log *log = calloc(1, sizeof *log);
    uint8_t *data = NULL;
    size_t size = 0;
    v2_fat_recovery how;
    int i;

    CHECK(image != NULL && log != NULL);
    if (image == NULL || log == NULL) {
        free(image);
        free(log);
        return;
    }
    CHECK(v2_fat_mount(&volume, image, (size_t)SECTORS * SECTOR) == V2_FAT_OK);
    CHECK(volume.source == V2_FAT_LAYOUT_BOOT_SECTOR);
    CHECK(volume.layout.root_start == 5 && volume.layout.data_start == 11);
    CHECK(volume.layout.cluster_count == 1221 && volume.layout.fat_bits == 12);
    CHECK(v2_fat_get(&volume, 0, 2) == 3 && v2_fat_get(&volume, 0, 3) == 4);
    CHECK(v2_fat_is_end(&volume, v2_fat_get(&volume, 0, 4)));

    CHECK(v2_fat_walk(&volume, record_visit, log) == V2_FAT_OK);
    CHECK(log->count == 12);
    CHECK(find_visit(log, "HELLO.TXT") == 0);
    i = find_visit(log, "LONGNAME0123456789.DAT");
    CHECK(i == 3 && strcmp(log->parents[i], "SUB") == 0);
    CHECK(find_visit(log, "\xE5OLD.TMP") == 4 && log->deleted[4]);
    CHECK(find_visit(log, "\xE5"
                          "ELETED.BIN") == 5 &&
          log->deleted[5]);
    i = find_visit(log, "\xE5\x82KANA.TXT");
    CHECK(i >= 0 && !log->deleted[i]);
    CHECK(find_visit(log, "VOLUME") >= 0);
    CHECK(find_visit(log, "IGNORED.BIN") < 0);
    CHECK(find_visit(log, ".") < 0 && find_visit(log, "..") < 0);
    CHECK(log->entries[0].date == TEST_DATE && log->entries[0].time == TEST_TIME);

    /* Contiguous and fragmented files. */
    CHECK(v2_fat_read(&volume, &log->entries[0], &data, &size) == V2_FAT_OK);
    CHECK(size == 2500 && data != NULL && data[0] == 0 && data[2499] == (uint8_t)(2499 % 251));
    free(data);
    CHECK(v2_fat_read(&volume, &log->entries[1], &data, &size) == V2_FAT_OK);
    CHECK(size == 1500 && data[0] == 0xA0 && data[1023] == 0xA0 && data[1024] == 0xA5 &&
          data[1499] == 0xA5);
    free(data);
    CHECK(v2_fat_read(&volume, &log->entries[3], &data, &size) == V2_FAT_OK);
    CHECK(size == 10 && memcmp(data, "long file!", 10) == 0);
    free(data);

    CHECK(v2_fat_scan(&volume, &stats) == V2_FAT_OK);
    CHECK(stats.files == 5 && stats.directories == 1 && stats.deleted == 5 && stats.labels == 1);
    CHECK(stats.file_bytes == 2500 + 1500 + 10 + 1024);
    CHECK(stats.clusters_allocated == 8 && stats.clusters_free == 1221 - 8);
    CHECK(stats.clusters_lost == 0 && stats.clusters_shared == 0 && stats.broken_chains == 0);
    CHECK(stats.fat_copy_mismatches == 2);

    /* Deleted files. */
    CHECK(v2_fat_recover(&volume, &log->entries[5], &data, &size, &how) == V2_FAT_OK);
    CHECK(how == V2_FAT_RECOVERY_BACKUP_CHAIN && size == 2048 && data[2047] == 'D');
    free(data);
    i = find_visit(log, "\xE5ONTIG.BIN");
    CHECK(v2_fat_recover(&volume, &log->entries[i], &data, &size, &how) == V2_FAT_OK);
    CHECK(how == V2_FAT_RECOVERY_CONTIGUOUS && size == 3000);
    free(data);
    i = find_visit(log, "\xE5OST.BIN");
    CHECK(v2_fat_recover(&volume, &log->entries[i], &data, &size, &how) == V2_FAT_OK);
    CHECK(how == V2_FAT_RECOVERY_LOST && data == NULL && size == 0);
    i = find_visit(log, "\xE5"
                        "ART.BIN");
    CHECK(v2_fat_recover(&volume, &log->entries[i], &data, &size, &how) == V2_FAT_OK);
    CHECK(how == V2_FAT_RECOVERY_PARTIAL && size == 1024);
    free(data);
    CHECK(v2_fat_recover(&volume, &log->entries[4], &data, &size, &how) == V2_FAT_OK);
    CHECK(how == V2_FAT_RECOVERY_EMPTY && data == NULL);

    {
        unsigned clusters[4];

        CHECK(v2_fat_free_clusters(&volume, clusters, 4) == 1221 - 8);
        CHECK(clusters[0] == 8 && clusters[1] == 9 && clusters[2] == 11 && clusters[3] == 12);
    }

    /* A chain that loops. */
    put_entry(image + (size_t)ROOT * SECTOR + 10 * 32, "LOOP", "BIN", NULL, 0x20, 50, 5000);
    set_both(image, 50, 51);
    set_both(image, 51, 50);
    log->count = 0;
    CHECK(v2_fat_walk(&volume, record_visit, log) == V2_FAT_OK);
    i = find_visit(log, "LOOP.BIN");
    CHECK(i >= 0);
    CHECK(v2_fat_read(&volume, &log->entries[i], &data, &size) == V2_FAT_CHAIN_LOOP);
    free(data);
    CHECK(v2_fat_scan(&volume, &stats) == V2_FAT_OK && stats.broken_chains == 1);

    /* No BPB: the standard 2HD layout applies when the FAT looks right. */
    memset(image, 0xB3, SECTOR);
    CHECK(v2_fat_mount(&volume, image, (size_t)SECTORS * SECTOR) == V2_FAT_OK);
    CHECK(volume.source == V2_FAT_LAYOUT_DEFAULT_2HD && volume.layout.data_start == 11);
    image[(size_t)FAT_START * SECTOR] = 0xF9;
    CHECK(v2_fat_mount(&volume, image, (size_t)SECTORS * SECTOR) == V2_FAT_NO_FILESYSTEM);
    CHECK(v2_fat_mount(&volume, image, 1000) == V2_FAT_NO_FILESYSTEM);

    free(log);
    free(image);
}

static void test_dim(void)
{
    const size_t track = (size_t)8 * SECTOR;
    const size_t size = V2_DIM_HEADER_SIZE + 153 * track;
    uint8_t *file = calloc(1, size + 5);
    uint8_t *raw = calloc(1, V2_XDF_2HD_SIZE);
    uint8_t *p;
    v2_disk_image image;

    CHECK(file != NULL && raw != NULL);
    if (file == NULL || raw == NULL) {
        free(file);
        free(raw);
        return;
    }
    file[0] = V2_DIM_MEDIA_2HD;
    for (unsigned t = 0; t < 154; ++t) {
        file[1 + t] = (t == 3) ? 0 : 1;
    }
    memcpy(file + V2_DIM_SIGNATURE_OFFSET, "DIFC HEADER  ", 13);
    p = file + V2_DIM_HEADER_SIZE;
    for (unsigned t = 0; t < 154; ++t) {
        if (t != 3) {
            memset(p, (int)t + 1, track);
            p += track;
        }
    }
    CHECK(v2_disk_image_parse(file, size, &image) == V2_IMAGE_OK);
    CHECK(image.container == V2_CONTAINER_DIM && image.tracks_present == 153);
    CHECK(image.track_count == 154 && image.sector_count == 1232 && image.trailing_bytes == 0);
    CHECK(!image.track_present[3] && image.track_present[4]);
    CHECK(v2_disk_image_sector(&image, 0)[0] == 1);
    CHECK(v2_disk_image_sector(&image, 3 * 8)[0] == 0);
    CHECK(v2_disk_image_sector(&image, 4 * 8 + 7)[SECTOR - 1] == 5);
    CHECK(v2_disk_image_sector(&image, 1232) == NULL);
    v2_disk_image_free(&image);

    CHECK(v2_disk_image_parse(file, size + 5, &image) == V2_IMAGE_OK && image.trailing_bytes == 5);
    v2_disk_image_free(&image);
    CHECK(v2_disk_image_parse(file, size - 1, &image) == V2_IMAGE_TRUNCATED);
    file[0] = 2;
    CHECK(v2_disk_image_parse(file, size, &image) == V2_IMAGE_UNSUPPORTED_MEDIA);

    CHECK(v2_disk_image_parse(raw, V2_XDF_2HD_SIZE, &image) == V2_IMAGE_OK);
    CHECK(image.container == V2_CONTAINER_XDF && image.sector_count == 1232);
    v2_disk_image_free(&image);
    CHECK(v2_disk_image_parse(raw, 1000, &image) == V2_IMAGE_UNKNOWN_CONTAINER);

    free(raw);
    free(file);
}

/* File lookup by path, as the disk set does it. */
static void test_read_path(void)
{
    uint8_t *image = build_volume();
    v2_fat_volume volume;
    uint8_t *data = NULL;
    size_t size = 0;
    const char *why = NULL;

    CHECK(image != NULL);
    if (image == NULL) {
        return;
    }
    CHECK(v2_fat_mount(&volume, image, (size_t)SECTORS * SECTOR) == V2_FAT_OK);

    CHECK(v2_fat_read_path(&volume, "hello.txt", &data, &size, &why));
    CHECK(size == 2500 && data != NULL && data[0] == 0 && data[2499] == (uint8_t)(2499 % 251u));
    free(data);

    CHECK(v2_fat_read_path(&volume, "sub/LongName0123456789.dat", &data, &size, &why));
    CHECK(size == 10 && data != NULL && memcmp(data, "long file!", 10) == 0);
    free(data);

    CHECK(!v2_fat_read_path(&volume, "SUB/OLD.TMP", &data, &size, &why)); /* deleted */
    CHECK(data == NULL && size == 0 && strcmp(why, "file not found") == 0);
    CHECK(!v2_fat_read_path(&volume, "SUB", &data, &size, &why)); /* a directory */
    CHECK(!v2_fat_read_path(&volume, "LONGNAME0123456789.DAT", &data, &size, &why)); /* not root */
    CHECK(!v2_fat_read_path(&volume, "NOPE.BIN", &data, &size, NULL));
    free(image);
}

/* The save carried by the image of disk B: cleared, and only that one. */
static void test_game_save(void)
{
    static const uint8_t signature[] = {0xB3, 0xDE, 0xA7, 0xD8, 0xBD, 0x32};
    v2_disk_set *set = calloc(1, sizeof *set);
    uint8_t *a = calloc(2, GAME_SAVE_SIZE);
    uint8_t *b = calloc(2, GAME_SAVE_SIZE);
    unsigned stage = 0;
    bool cleared = true;

    CHECK(set != NULL && a != NULL && b != NULL);
    if (set == NULL || a == NULL || b == NULL) {
        free(set);
        free(a);
        free(b);
        return;
    }
    set->count = 2;
    set->disks[0].number = 1;
    set->disks[1].number = GAME_SAVE_DISK;
    set->disks[0].mounted = set->disks[1].mounted = true;
    set->disks[0].image.data = a;
    set->disks[1].image.data = b;
    set->disks[0].image.size = set->disks[1].image.size = 2 * GAME_SAVE_SIZE;
    memcpy(a, signature, sizeof signature);
    memset(b, 0x5A, 2 * GAME_SAVE_SIZE);

    /* Disk B without a save: nothing changes. */
    CHECK(!game_save_signed(b));
    CHECK(!game_save_clear(set, &stage) && stage == 0 && b[0] == 0x5A);

    /* A save at scene 16: cleared, the next sector kept; disk A untouched. */
    memcpy(b, signature, sizeof signature);
    b[GAME_SAVE_STAGE_OFFSET] = 0x00;
    b[GAME_SAVE_STAGE_OFFSET + 1] = 0x10;
    CHECK(game_save_signed(b));
    CHECK(game_save_clear(set, &stage) && stage == 16);
    for (size_t i = 0; i < GAME_SAVE_SIZE; ++i) {
        cleared = cleared && b[i] == 0;
    }
    CHECK(cleared && b[GAME_SAVE_SIZE] == 0x5A);
    CHECK(game_save_signed(a));
    CHECK(!game_save_clear(set, NULL)); /* once */

    /* Disk B not mounted: nothing to clear. */
    memcpy(b, signature, sizeof signature);
    set->disks[1].mounted = false;
    CHECK(!game_save_clear(set, NULL) && game_save_signed(b));

    free(set);
    free(a);
    free(b);
}

void test_disk(void)
{
    test_fat_volume();
    test_dim();
    test_read_path();
    test_game_save();
}
