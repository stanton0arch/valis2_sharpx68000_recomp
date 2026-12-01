/*
 * The game's disk set.
 */
#include "disk/disk_set.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/compiler.h"
#include "base/log.h"

#define LOG_TAG "disk"

enum { MAX_DISK_NUMBER = 99 };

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

static bool is_image_name(const char *name)
{
    const size_t length = strlen(name);

    return length > 4 && (equals_ignore_case(name + length - 4, ".dim") ||
                          equals_ignore_case(name + length - 4, ".xdf"));
}

bool v2_disk_set_find_rom_dir(char *out, size_t capacity)
{
    static const char *const relative[] = {"../rom", "../../rom", "../../../rom",
                                           "../../../../rom"};
    char exe_dir[V2_PATH_CAPACITY];
    char candidate[V2_PATH_CAPACITY];
    const bool have_exe_dir = v2_fs_executable_dir(exe_dir, sizeof exe_dir);

    /* Next to the executable first: a folder ready to play run from anywhere. */
    if (have_exe_dir && v2_path_join(candidate, sizeof candidate, exe_dir, "rom") &&
        v2_fs_is_dir(candidate)) {
        return v2_fs_absolute(candidate, out, capacity);
    }
    if (v2_fs_is_dir("rom")) {
        return v2_fs_absolute("rom", out, capacity);
    }
    if (!have_exe_dir) {
        return false;
    }
    for (size_t i = 0; i < V2_ARRAY_COUNT(relative); ++i) {
        if (v2_path_join(candidate, sizeof candidate, exe_dir, relative[i]) &&
            v2_fs_is_dir(candidate)) {
            return v2_fs_absolute(candidate, out, capacity);
        }
    }
    return false;
}

/* ---------------------------------------------------------------------------------------------
 * Path lookup
 */

typedef struct lookup {
    const char *parent; /* directory part, "" for the root */
    const char *name;
    v2_fat_dirent entry;
    bool found;
} lookup;

static bool find_entry(void *context, const v2_fat_dirent *entry, const char *parent)
{
    lookup *l = context;

    if (!entry->deleted &&
        (entry->attributes & (V2_FAT_ATTR_DIRECTORY | V2_FAT_ATTR_VOLUME)) == 0 &&
        equals_ignore_case(parent, l->parent) && equals_ignore_case(entry->name, l->name)) {
        l->entry = *entry;
        l->found = true;
        return false;
    }
    return true;
}

/* Finds the entry of a path; false with *why set when it is not found. */
static bool find_path(const v2_fat_volume *volume, const char *path, v2_fat_dirent *entry,
                      const char **why)
{
    char parent[V2_FAT_PATH_CAPACITY];
    const char *slash = strrchr(path, '/');
    lookup l;

    memset(&l, 0, sizeof l);
    if (slash != NULL) {
        const size_t length = (size_t)(slash - path);

        if (length >= sizeof parent) {
            if (why != NULL) {
                *why = "path too long";
            }
            return false;
        }
        memcpy(parent, path, length);
        parent[length] = '\0';
        l.name = slash + 1;
    } else {
        parent[0] = '\0';
        l.name = path;
    }
    l.parent = parent;
    v2_fat_walk(volume, find_entry, &l);
    if (!l.found) {
        if (why != NULL) {
            *why = "file not found";
        }
        return false;
    }
    *entry = l.entry;
    return true;
}

bool v2_fat_find_path(const v2_fat_volume *volume, const char *path, v2_fat_dirent *entry)
{
    return find_path(volume, path, entry, NULL);
}

bool v2_fat_read_path(const v2_fat_volume *volume, const char *path, uint8_t **data, size_t *size,
                      const char **why)
{
    v2_fat_dirent entry;
    v2_fat_status status;

    *data = NULL;
    *size = 0;
    if (!find_path(volume, path, &entry, why)) {
        return false;
    }
    status = v2_fat_read(volume, &entry, data, size);
    if (status != V2_FAT_OK && status != V2_FAT_CHAIN_LONG) {
        free(*data);
        *data = NULL;
        *size = 0;
        if (why != NULL) {
            *why = v2_fat_status_text(status);
        }
        return false;
    }
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * Opening
 */

static unsigned read_disk_number(const v2_fat_volume *volume)
{
    uint8_t *data = NULL;
    size_t size = 0;
    unsigned number = 0;
    size_t i = 0;

    if (!v2_fat_read_path(volume, "DISKNO.TXT", &data, &size, NULL)) {
        return 0;
    }
    while (i < size && data[i] == ' ') {
        ++i;
    }
    for (; i < size && data[i] >= '0' && data[i] <= '9' && number <= MAX_DISK_NUMBER; ++i) {
        number = number * 10 + (unsigned)(data[i] - '0');
    }
    free(data);
    return number <= MAX_DISK_NUMBER ? number : 0;
}

static void open_disk(v2_game_disk *disk)
{
    v2_image_status image_status;
    v2_fat_status fat_status;

    if (!v2_fs_read_file(disk->path, V2_DISK_SET_MAX_IMAGE_SIZE, &disk->file, &disk->file_size)) {
        snprintf(disk->error, sizeof disk->error, "cannot read the file: %s", strerror(errno));
        return;
    }
    image_status = v2_disk_image_parse(disk->file, disk->file_size, &disk->image);
    if (image_status != V2_IMAGE_OK) {
        snprintf(disk->error, sizeof disk->error, "%s", v2_image_status_text(image_status));
        return;
    }
    fat_status = v2_fat_mount(&disk->volume, disk->image.data, disk->image.size);
    if (fat_status != V2_FAT_OK) {
        snprintf(disk->error, sizeof disk->error, "%s", v2_fat_status_text(fat_status));
        return;
    }
    disk->number = read_disk_number(&disk->volume);
    disk->mounted = true;
}

typedef struct name_list {
    char names[V2_DISK_SET_MAX][256];
    size_t count;
    bool overflow;
} name_list;

static bool collect_image(void *context, const char *name, bool is_dir)
{
    name_list *list = context;

    if (is_dir || !is_image_name(name)) {
        return true;
    }
    if (list->count == V2_DISK_SET_MAX) {
        list->overflow = true;
        return false;
    }
    snprintf(list->names[list->count++], sizeof list->names[0], "%s", name);
    return true;
}

static int compare_names(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

static int compare_disks(const void *a, const void *b)
{
    const v2_game_disk *x = a;
    const v2_game_disk *y = b;

    if (x->number != y->number) {
        return x->number < y->number ? -1 : 1;
    }
    return strcmp(x->path, y->path);
}

static bool number_taken(const v2_disk_set *set, unsigned number)
{
    for (size_t i = 0; i < set->count; ++i) {
        if (set->disks[i].number == number) {
            return true;
        }
    }
    return false;
}

size_t v2_disk_set_open_dir(v2_disk_set *set, const char *dir)
{
    name_list *list = calloc(1, sizeof *list);
    size_t mounted = 0;

    memset(set, 0, sizeof *set);
    if (list == NULL) {
        return 0;
    }
    if (!v2_fs_list_dir(dir, collect_image, list)) {
        V2_LOGE(LOG_TAG, "cannot list %s: %s", dir, strerror(errno));
        free(list);
        return 0;
    }
    qsort(list->names, list->count, sizeof list->names[0], compare_names);
    set->overflow = list->overflow;
    for (size_t i = 0; i < list->count; ++i) {
        v2_game_disk *disk = &set->disks[set->count++];

        v2_path_join(disk->path, sizeof disk->path, dir, list->names[i]);
        open_disk(disk);
        if (!disk->mounted) {
            V2_LOGW(LOG_TAG, "%s: %s", disk->path, disk->error);
        }
    }
    free(list);

    /* Duplicate numbers lose their number; then unnumbered disks take the free ones. */
    for (size_t i = 0; i < set->count; ++i) {
        for (size_t j = i + 1; j < set->count; ++j) {
            if (set->disks[i].number != 0 && set->disks[j].number == set->disks[i].number) {
                set->disks[j].number = 0;
            }
        }
    }
    for (size_t i = 0; i < set->count; ++i) {
        v2_game_disk *disk = &set->disks[i];

        if (disk->number == 0) {
            unsigned number = 1;

            while (number_taken(set, number)) {
                ++number;
            }
            disk->number = number;
            disk->numbered_by_position = true;
        }
        if (disk->mounted) {
            ++mounted;
        }
    }
    /* Moving the structures is safe: the volumes point to the heap copies of the sectors. */
    qsort(set->disks, set->count, sizeof set->disks[0], compare_disks);
    return mounted;
}

void v2_disk_set_close(v2_disk_set *set)
{
    for (size_t i = 0; i < set->count; ++i) {
        v2_disk_image_free(&set->disks[i].image);
        free(set->disks[i].file);
    }
    memset(set, 0, sizeof *set);
}

const v2_game_disk *v2_disk_set_disk(const v2_disk_set *set, unsigned number)
{
    for (size_t i = 0; i < set->count; ++i) {
        if (set->disks[i].number == number && set->disks[i].mounted) {
            return &set->disks[i];
        }
    }
    return NULL;
}

bool v2_disk_set_read(const v2_disk_set *set, unsigned number, const char *path, uint8_t **data,
                      size_t *size, const char **why)
{
    const v2_game_disk *disk = v2_disk_set_disk(set, number);

    if (disk == NULL) {
        *data = NULL;
        *size = 0;
        if (why != NULL) {
            *why = "disk not available";
        }
        return false;
    }
    return v2_fat_read_path(&disk->volume, path, data, size, why);
}
