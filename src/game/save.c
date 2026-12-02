/*
 * The save carried by the image of disk B, left out.
 */
#include "game/save.h"

#include <string.h>

#include "base/bytes.h"

bool game_save_signed(const uint8_t *sector)
{
    static const uint8_t signature[GAME_SAVE_SIGNATURE_SIZE] = {0xB3, 0xDE, 0xA7, 0xD8, 0xBD, 0x32};

    return memcmp(sector, signature, sizeof signature) == 0;
}

bool game_save_clear(v2_disk_set *set, unsigned *stage)
{
    for (size_t i = 0; i < set->count; ++i) {
        v2_game_disk *disk = &set->disks[i];

        if (disk->number != GAME_SAVE_DISK || !disk->mounted) {
            continue;
        }
        if (disk->image.data == NULL || disk->image.size < GAME_SAVE_SIZE ||
            !game_save_signed(disk->image.data)) {
            return false;
        }
        if (stage != NULL) {
            *stage = v2_read_be16(disk->image.data + GAME_SAVE_STAGE_OFFSET);
        }
        memset(disk->image.data, 0, GAME_SAVE_SIZE);
        return true;
    }
    return false;
}
