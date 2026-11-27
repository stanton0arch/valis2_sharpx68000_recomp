/*
 * Virtual floppy drives.
 *
 * The game runs with two 2HD drives and asks for disk changes. All the disk
 * images are mounted at once; a drive holds one of them at a time. When the
 * game ejects a disk, the drive reports "no disk" for one status check and
 * then holds the disk chosen for it: the one the game asked for when it is
 * known, otherwise the next disk not already in the other drive.
 *
 * Sector writes (the game saves its progress on a disk) change the image in
 * memory only. The written sectors are kept in a save directory, one file per
 * disk ("diskN.sectors": records of a 4-byte big-endian sector number and the
 * sector bytes), and applied again when the drives are opened: the original
 * image files are never modified.
 */
#ifndef V2_HLE_FDD_H
#define V2_HLE_FDD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "base/fs.h"
#include "disk/disk_set.h"

enum { V2_FDD_DRIVES = 2, V2_FDD_SECTOR_SIZE = 1024, V2_FDD_SECTORS = 77 * 2 * 8 };

/* _B_DRVCHK status bits. */
enum {
    V2_FDD_STATUS_INSERTED = 0x02,
    V2_FDD_STATUS_NOT_READY = 0x04,
    V2_FDD_STATUS_WRITE_PROTECT = 0x08,
    V2_FDD_STATUS_EJECT_INHIBIT = 0x40
};

typedef struct v2_fdd_drive {
    unsigned disk;         /* disk number, 0 when empty */
    unsigned next_disk;    /* disk to insert after an eject */
    unsigned empty_checks; /* status checks left that report an empty drive */
    bool eject_inhibit;
} v2_fdd_drive;

typedef struct v2_fdd {
    v2_disk_set *set;
    v2_fdd_drive drive[V2_FDD_DRIVES];
    char save_dir[V2_PATH_CAPACITY];
    uint8_t written[V2_DISK_SET_MAX][V2_FDD_SECTORS / 8];
    uint64_t sectors_read;
    uint64_t sectors_written;
    unsigned ejects;
} v2_fdd;

/*
 * Prepares the drives over a mounted disk set and applies the saved sectors
 * found in save_dir (which may be empty or missing). Drive 0 gets disk 1,
 * drive 1 gets disk 2.
 */
void v2_fdd_init(v2_fdd *fdd, v2_disk_set *set, const char *save_dir);

/* Disk number in a drive (0 = empty). */
unsigned v2_fdd_disk(const v2_fdd *fdd, unsigned drive);
void v2_fdd_insert(v2_fdd *fdd, unsigned drive, unsigned disk);

/* Mounted volume of the disk in a drive, or NULL when the drive is empty. */
const v2_fat_volume *v2_fdd_volume(const v2_fdd *fdd, unsigned drive);

/*
 * Reads or writes count sectors from logical sector lba (0-based). Returns
 * false when the drive is empty or the range is outside the disk.
 */
bool v2_fdd_read(v2_fdd *fdd, unsigned drive, unsigned lba, unsigned count, uint8_t *out);
bool v2_fdd_write(v2_fdd *fdd, unsigned drive, unsigned lba, unsigned count, const uint8_t *data);

/* Ejects the disk; wanted is the disk to insert next, or 0 to take the next one in turn. */
void v2_fdd_eject(v2_fdd *fdd, unsigned drive, unsigned wanted);

/* Status check (_B_DRVCHK mode 0): completes a pending disk change. */
unsigned v2_fdd_status(v2_fdd *fdd, unsigned drive);

#endif
