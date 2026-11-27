/*
 * The game's 68000 programs.
 */
#include "game/programs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/compiler.h"
#include "formats/a68.h"

static const game_program k_programs[] = {
    {"VBOOT", 1, "VBOOT.X", 0x800000},
    {"GLANG", 1, "GLANG.A68", 0},
    {"SND_XDRV", 1, "SND_XDRV.X", 0x900000},
    {"VAL1", 1, "VAL1.Z", 0},
    {"ACT3", 3, "ACT3.A68", 0},
    {"ACT4", 3, "ACT4.A68", 0},
    {"ACT5", 4, "ACT5.A68", 0},
    {"MMODE", 4, "MMODE.A68", 0},
    {"ENDING", 5, "ENDING.A68", 0},
};

size_t game_program_count(void)
{
    return V2_ARRAY_COUNT(k_programs);
}

const game_program *game_program_at(size_t index)
{
    return index < V2_ARRAY_COUNT(k_programs) ? &k_programs[index] : NULL;
}

static int ascii_upper(int c)
{
    return (c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c;
}

const game_program *game_program_find(const char *name)
{
    for (size_t i = 0; i < V2_ARRAY_COUNT(k_programs); ++i) {
        const char *n = k_programs[i].name;
        size_t j = 0;

        while (n[j] != '\0' &&
               ascii_upper((unsigned char)n[j]) == ascii_upper((unsigned char)name[j])) {
            ++j;
        }
        if (n[j] == '\0' && name[j] == '\0') {
            return &k_programs[i];
        }
    }
    return NULL;
}

bool game_program_packed(const game_program *p)
{
    const size_t length = strlen(p->path);

    return length > 4 && strcmp(p->path + length - 4, ".A68") == 0;
}

bool game_program_read(const game_program *p, const v2_disk_set *set, uint8_t **data, size_t *size,
                       char *error, size_t error_capacity)
{
    uint8_t *file = NULL;
    size_t file_size = 0;
    const char *why = NULL;

    *data = NULL;
    *size = 0;
    if (!v2_disk_set_read(set, p->disk, p->path, &file, &file_size, &why)) {
        snprintf(error, error_capacity, "disk %u, %s: %s", p->disk, p->path, why);
        return false;
    }
    if (game_program_packed(p)) {
        v2_a68_header header;
        uint8_t *unpacked;
        v2_a68_result r;

        if (!v2_a68_read_header(file, file_size, &header) ||
            (unpacked = malloc(header.unpacked_size > 0 ? header.unpacked_size : 1)) == NULL) {
            snprintf(error, error_capacity, "%s: not a valid .A68 file", p->path);
            free(file);
            return false;
        }
        r = v2_a68_unpack(file, file_size, unpacked, header.unpacked_size);
        free(file);
        if (r.status != V2_A68_OK) {
            snprintf(error, error_capacity, "%s: %s", p->path, v2_a68_status_text(r.status));
            free(unpacked);
            return false;
        }
        file = unpacked;
        file_size = header.unpacked_size;
    }
    *data = file;
    *size = file_size;
    return true;
}
