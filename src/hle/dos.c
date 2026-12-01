/*
 * Human68k DOS calls: processes, memory blocks and files.
 *
 * Memory is a chain of blocks with the Human68k 16-byte header (previous
 * block, owner process, end address, next block). A process owns a block that
 * starts with its process information ($100 bytes: the header, the
 * environment and command line pointers, the bss, heap and stack addresses,
 * the parent's stack pointers, its path and name), followed by the program.
 * As under Human68k a program receives all the free memory it is loaded in,
 * with A0 = its block, A1 = end of its bss, A2 = command line,
 * A3 = environment, A4 = entry point, and its user stack at the end of the
 * block.
 *
 * Files are read from the virtual floppy drives (A: is drive 0, B: drive 1).
 * Creating or writing files is not supported: the game only does it in
 * development features.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"
#include "base/crc32.h"
#include "base/log.h"
#include "formats/human_exe.h"
#include "game/programs.h"
#include "hle/hle_internal.h"
#include "x68k/x68k_names.h"

#define LOG_TAG "dos"

enum {
    DOS_EFUNCTION = -1,
    DOS_ENOENT = -2,
    DOS_EMFILE = -4,
    DOS_EBADF = -6,
    DOS_ENOMEM = -8,
    DOS_EBADPTR = -9,
    DOS_EEXEC = -11,
    DOS_EMODE = -12,
    DOS_ENAME = -13,
    DOS_EPARAM = -14,
    DOS_EDRIVE = -15,
    DOS_EWRITE = -19,
    DOS_ESEEK = -25,
    DOS_ESUPER = -26
};

static uint32_t align16(uint32_t value)
{
    return (value + 15u) & ~15u;
}

static v2_m68k_cpu *cpu_of(v2_hle *h)
{
    return &h->m->cpu;
}

static dos_process *current_process(v2_hle *h)
{
    return h->process_count > 0 ? &h->process[h->process_count - 1] : NULL;
}

static uint32_t current_psp(v2_hle *h)
{
    const dos_process *p = current_process(h);

    return p != NULL ? p->psp : 0;
}

/* Program that made the DOS call being served (GLANG calls DOS within VBOOT's process). */
static const char *current_name(v2_hle *h)
{
    const dos_process *p = current_process(h);
    const char *module = hle_module_at(h, h->dos_caller);

    if (strcmp(module, "?") != 0) {
        return module;
    }
    return p != NULL ? p->name : "?";
}

/* ---------------------------------------------------------------------------------------------
 * Memory blocks
 */

static void write_headers(v2_hle *h)
{
    for (size_t i = 0; i < h->block_count; ++i) {
        const dos_block *b = &h->block[i];

        hle_write32(h, b->start, i > 0 ? h->block[i - 1].start : 0);
        hle_write32(h, b->start + 4, b->owner);
        hle_write32(h, b->start + 8, b->end);
        hle_write32(h, b->start + 12, i + 1 < h->block_count ? h->block[i + 1].start : 0);
    }
}

static int find_block(const v2_hle *h, uint32_t start)
{
    for (size_t i = 0; i < h->block_count; ++i) {
        if (h->block[i].start == start) {
            return (int)i;
        }
    }
    return -1;
}

/* First free gap of at least size bytes, or the largest one when size is 0. */
static bool find_gap(const v2_hle *h, uint32_t size, uint32_t *start, uint32_t *end)
{
    uint32_t cursor = HLE_USER_MEMORY;
    uint32_t best_start = 0;
    uint32_t best_end = 0;

    for (size_t i = 0; i <= h->block_count; ++i) {
        const uint32_t limit = i < h->block_count ? h->block[i].start : h->memory_end;

        if (limit > cursor) {
            if (size != 0 && limit - cursor >= size) {
                *start = cursor;
                *end = limit;
                return true;
            }
            if (limit - cursor > best_end - best_start) {
                best_start = cursor;
                best_end = limit;
            }
        }
        if (i < h->block_count) {
            cursor = align16(h->block[i].end);
        }
    }
    if (size == 0 && best_end > best_start) {
        *start = best_start;
        *end = best_end;
        return true;
    }
    return false;
}

static bool insert_block(v2_hle *h, uint32_t start, uint32_t end, uint32_t owner)
{
    size_t i = 0;

    if (h->block_count == DOS_MAX_BLOCKS) {
        return false;
    }
    while (i < h->block_count && h->block[i].start < start) {
        ++i;
    }
    memmove(&h->block[i + 1], &h->block[i], (h->block_count - i) * sizeof h->block[0]);
    h->block[i].start = start;
    h->block[i].end = end;
    h->block[i].owner = owner;
    ++h->block_count;
    write_headers(h);
    return true;
}

static void remove_block(v2_hle *h, size_t index)
{
    memmove(&h->block[index], &h->block[index + 1],
            (h->block_count - index - 1) * sizeof h->block[0]);
    --h->block_count;
    write_headers(h);
}

static uint32_t dos_setblock(v2_hle *h, uint32_t pointer, uint32_t length)
{
    const int index = find_block(h, pointer - 16);
    uint32_t limit;
    uint32_t end;

    if (index < 0) {
        return (uint32_t)DOS_EBADPTR;
    }
    limit = (size_t)index + 1 < h->block_count ? h->block[index + 1].start : h->memory_end;
    end = pointer + (length & 0xFFFFFFu);
    if (end > limit) {
        return 0x81000000u | (limit - pointer);
    }
    h->block[index].end = end;
    write_headers(h);
    return 0;
}

static uint32_t dos_malloc(v2_hle *h, uint32_t length)
{
    uint32_t start;
    uint32_t end;

    length &= 0xFFFFFFu;
    if (find_gap(h, align16(length) + 16u, &start, &end) &&
        insert_block(h, start, start + 16u + length, current_psp(h))) {
        return start + 16u;
    }
    if (find_gap(h, 0, &start, &end) && end - start > 16u) {
        return 0x81000000u | (end - start - 16u);
    }
    return 0x82000000u;
}

static uint32_t dos_mfree(v2_hle *h, uint32_t pointer)
{
    if (pointer == 0) {
        const uint32_t psp = current_psp(h);

        for (size_t i = h->block_count; i-- > 0;) {
            if (h->block[i].owner == psp && h->block[i].start != psp) {
                remove_block(h, i);
            }
        }
        return 0;
    }
    {
        const int index = find_block(h, pointer - 16);

        if (index < 0) {
            return (uint32_t)DOS_EBADPTR;
        }
        remove_block(h, (size_t)index);
        return 0;
    }
}

/* ---------------------------------------------------------------------------------------------
 * Paths and files
 */

static int parse_path(const v2_hle *h, const char *name, unsigned *drive, char *path,
                      size_t capacity)
{
    const char *p = name;
    unsigned d = h->current_drive;
    size_t n = 0;

    if (isalpha((unsigned char)p[0]) && p[1] == ':') {
        d = (unsigned)(toupper((unsigned char)p[0]) - 'A');
        p += 2;
    }
    while (*p == '\\' || *p == '/') {
        ++p;
    }
    for (; *p != '\0' && n + 1 < capacity; ++p) {
        path[n++] = *p == '\\' ? '/' : *p;
    }
    while (n > 0 && path[n - 1] == ' ') {
        --n;
    }
    path[n] = '\0';
    if (d >= V2_FDD_DRIVES) {
        return DOS_EDRIVE;
    }
    if (n == 0) {
        return DOS_ENAME;
    }
    *drive = d;
    return 0;
}

static int read_file(v2_hle *h, const char *name, unsigned *drive, uint8_t **data, size_t *size)
{
    char path[256];
    const v2_fat_volume *volume;
    const char *why = NULL;
    const int status = parse_path(h, name, drive, path, sizeof path);

    if (status < 0) {
        return status;
    }
    volume = v2_fdd_volume(&h->fdd, *drive);
    if (volume == NULL) {
        return DOS_EDRIVE;
    }
    if (!v2_fat_read_path(volume, path, data, size, &why)) {
        V2_LOGD(LOG_TAG, "%s on drive %u (disk %u): %s", path, *drive, v2_fdd_disk(&h->fdd, *drive),
                why != NULL ? why : "error");
        return DOS_ENOENT;
    }
    return 0;
}

static void close_file(dos_file *f)
{
    free(f->data);
    memset(f, 0, sizeof *f);
}

/* Where a file lies, for the access times: its drive and its size in sectors. */
typedef struct file_place {
    unsigned drive;
    size_t sectors;
    unsigned sector_size;
} file_place;

static bool locate_file(v2_hle *h, const char *name, file_place *place)
{
    char path[256];
    const v2_fat_volume *volume;
    v2_fat_dirent entry;

    memset(place, 0, sizeof *place);
    if (parse_path(h, name, &place->drive, path, sizeof path) < 0) {
        return false;
    }
    volume = v2_fdd_volume(&h->fdd, place->drive);
    if (volume == NULL || volume->layout.sector_size == 0 ||
        !v2_fat_find_path(volume, path, &entry)) {
        return false;
    }
    place->sector_size = volume->layout.sector_size;
    place->sectors = (entry.size + place->sector_size - 1) / place->sector_size;
    return true;
}

/*
 * Starts the wait of a new DOS call for the time the drive takes for its
 * sectors. Returns true when the call completes now.
 */
static bool access_time(v2_hle *h, unsigned number, unsigned drive, size_t sectors)
{
    const uint64_t now = cpu_of(h)->cycles;
    const uint64_t until = v2_fdd_access(&h->fdd, drive, sectors, now);

    V2_LOGT(LOG_TAG, "frame %llu: %s: %zu sectors on drive %u, %.1f ms",
            (unsigned long long)h->m->raster.frame, v2_dos_name(number), sectors, drive,
            (double)(until - now) / 10000.0);
    return hle_call_delay(h, HLE_CALL_DOS + number, until);
}

/* _OPEN and _EXEC first read a directory sector, _EXEC then the whole program. */
static bool open_time(v2_hle *h, unsigned number, uint32_t name_address, bool whole_file)
{
    char name[128];
    file_place place;

    switch (hle_call_timing(h, HLE_CALL_DOS + number)) {
    case HLE_TIMING_WAIT:
        return false;
    case HLE_TIMING_DONE:
        return true;
    default:
        break;
    }
    hle_read_string(h, name_address, name, sizeof name);
    if (!locate_file(h, name, &place)) {
        return true; /* the call fails at once */
    }
    return access_time(h, number, place.drive, 1 + (whole_file ? place.sectors : 0));
}

/* _READ reads the sectors under the requested bytes, except one the system still holds. */
static bool read_time(v2_hle *h, unsigned handle, uint32_t length)
{
    const dos_file *f;
    size_t first;
    size_t last;
    size_t count;

    switch (hle_call_timing(h, HLE_CALL_DOS + 0x3F)) {
    case HLE_TIMING_WAIT:
        return false;
    case HLE_TIMING_DONE:
        return true;
    default:
        break;
    }
    f = (handle >= DOS_FIRST_FILE && handle < DOS_MAX_FILES && h->file[handle].used)
            ? &h->file[handle]
            : NULL;
    if (f == NULL || f->sector_size == 0 || f->position >= f->size || length == 0) {
        return true;
    }
    count = f->size - f->position < length ? f->size - f->position : length;
    first = f->position / f->sector_size;
    last = (f->position + count - 1) / f->sector_size;
    if ((long)first == f->buffered) {
        ++first;
    }
    if (first > last) {
        return true; /* all in the system's buffer */
    }
    return access_time(h, 0x3F, f->drive, last - first + 1);
}

static uint32_t dos_open(v2_hle *h, uint32_t name_address, unsigned mode)
{
    char name[128];
    dos_file *f = NULL;
    unsigned drive = 0;
    uint8_t *data = NULL;
    size_t size = 0;
    int status;
    int handle = -1;

    hle_read_string(h, name_address, name, sizeof name);
    if ((mode & 3u) != 0) {
        V2_LOGW(LOG_TAG, "%s: _OPEN \"%s\" for writing (mode %u) is not supported", current_name(h),
                name, mode);
        return (uint32_t)DOS_EWRITE;
    }
    for (int i = DOS_FIRST_FILE; i < DOS_MAX_FILES; ++i) {
        if (!h->file[i].used) {
            handle = i;
            break;
        }
    }
    if (handle < 0) {
        return (uint32_t)DOS_EMFILE;
    }
    status = read_file(h, name, &drive, &data, &size);
    if (status < 0) {
        V2_LOGI(LOG_TAG, "%s: _OPEN \"%s\" -> error %d", current_name(h), name, status);
        return (uint32_t)status;
    }
    f = &h->file[handle];
    f->used = true;
    f->owner = current_psp(h);
    f->drive = drive;
    f->data = data;
    f->size = size;
    f->position = 0;
    f->mode = mode;
    f->buffered = -1;
    snprintf(f->name, sizeof f->name, "%s", name);
    {
        file_place place;

        if (locate_file(h, name, &place)) {
            f->sector_size = place.sector_size;
        }
    }
    V2_LOGI(LOG_TAG, "%s: _OPEN \"%s\" (drive %u, disk %u, %zu bytes) -> handle %d",
            current_name(h), name, drive, v2_fdd_disk(&h->fdd, drive), size, handle);
    return (uint32_t)handle;
}

static dos_file *file_of(v2_hle *h, unsigned handle)
{
    if (handle < DOS_FIRST_FILE || handle >= DOS_MAX_FILES || !h->file[handle].used) {
        return NULL;
    }
    return &h->file[handle];
}

static void log_output(v2_hle *h, const char *what, const char *text)
{
    char printable[512];

    hle_printable(text, printable, sizeof printable);
    V2_LOGI(LOG_TAG, "%s: %s \"%s\"", current_name(h), what, printable);
}

static uint32_t dos_read(v2_hle *h, unsigned handle, uint32_t buffer, uint32_t length)
{
    dos_file *f = file_of(h, handle);
    size_t count;

    if (handle < DOS_FIRST_FILE) {
        return 0; /* standard input: nothing typed */
    }
    if (f == NULL) {
        return (uint32_t)DOS_EBADF;
    }
    count = f->size - f->position;
    if (count > length) {
        count = length;
    }
    hle_copy_in(h, buffer, f->data + f->position, count);
    f->position += count;
    if (count > 0 && f->sector_size != 0) {
        /* A sector read in part stays in the system's buffer. */
        f->buffered = (f->position % f->sector_size) != 0
                          ? (long)((f->position - 1) / f->sector_size)
                          : -1;
    }
    V2_LOGI(LOG_TAG, "%s: _READ handle %u (\"%s\"), %zu bytes to $%06X", current_name(h), handle,
            f->name, count, buffer);
    return (uint32_t)count;
}

static uint32_t dos_write(v2_hle *h, unsigned handle, uint32_t buffer, uint32_t length)
{
    if (handle == 1 || handle == 2) {
        char text[256];
        const size_t count = length < sizeof text - 1 ? length : sizeof text - 1;

        hle_copy_out(h, buffer, (uint8_t *)text, count);
        text[count] = '\0';
        log_output(h, "_WRITE", text);
        return length;
    }
    V2_LOGW(LOG_TAG, "%s: _WRITE to handle %u is not supported", current_name(h), handle);
    return (uint32_t)DOS_EWRITE;
}

static uint32_t dos_seek(v2_hle *h, unsigned handle, int32_t offset, unsigned mode)
{
    dos_file *f = file_of(h, handle);
    int64_t position;

    if (f == NULL) {
        return (uint32_t)DOS_EBADF;
    }
    switch (mode) {
    case 0:
        position = offset;
        break;
    case 1:
        position = (int64_t)f->position + offset;
        break;
    case 2:
        position = (int64_t)f->size + offset;
        break;
    default:
        return (uint32_t)DOS_EPARAM;
    }
    if (position < 0 || position > (int64_t)f->size) {
        return (uint32_t)DOS_ESEEK;
    }
    f->position = (size_t)position;
    return (uint32_t)position;
}

static void close_files_of(v2_hle *h, uint32_t psp)
{
    for (int i = DOS_FIRST_FILE; i < DOS_MAX_FILES; ++i) {
        if (h->file[i].used && (psp == 0 || h->file[i].owner == psp)) {
            close_file(&h->file[i]);
        }
    }
}

/* ---------------------------------------------------------------------------------------------
 * Processes
 */

/* Name of the game program stored as this file, for the trace; NULL if none. */
static const game_program *known_program(const char *path)
{
    const char *name = path;

    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '\\' || *p == '/' || *p == ':') {
            name = p + 1;
        }
    }
    for (size_t i = 0; i < game_program_count(); ++i) {
        const game_program *program = game_program_at(i);
        const char *a = program->path;
        const char *b = name;

        while (*a != '\0' && toupper((unsigned char)*a) == toupper((unsigned char)*b)) {
            ++a;
            ++b;
        }
        if (*a == '\0' && *b == '\0') {
            return program;
        }
    }
    return NULL;
}

/* Loads a program into the largest free block and creates its process (not started). */
static int load_process(v2_hle *h, const char *path, uint32_t command_line, uint32_t environment,
                        dos_process **out)
{
    uint8_t *file = NULL;
    size_t file_size = 0;
    unsigned drive;
    v2_exe_info info;
    v2_exe_status status;
    uint32_t start;
    uint32_t end;
    uint32_t load;
    uint32_t total;
    uint8_t *ram;
    dos_process *p;
    const game_program *program;
    uint32_t file_crc;
    int result = read_file(h, path, &drive, &file, &file_size);

    if (result < 0) {
        return result;
    }
    file_crc = v2_crc32(file, file_size);
    if (h->process_count == DOS_MAX_PROCESSES) {
        free(file);
        return DOS_ENOMEM;
    }
    status = v2_exe_parse(file, file_size, &info);
    if (status != V2_EXE_OK) {
        V2_LOGW(LOG_TAG, "%s: %s", path, v2_exe_status_text(status));
        free(file);
        return DOS_EEXEC;
    }
    if (!find_gap(h, 0, &start, &end)) {
        free(file);
        return DOS_ENOMEM;
    }
    total = info.text_size + info.data_size + info.bss_size;
    load = info.format == V2_EXE_X ? start + DOS_PSP_SIZE : info.base;
    if (load < start + DOS_PSP_SIZE || (uint64_t)load + total + 16u > end) {
        V2_LOGW(LOG_TAG, "%s: $%06X-$%06X does not fit in the free memory $%06X-$%06X", path, load,
                load + total, start, end);
        free(file);
        return DOS_ENOMEM;
    }
    ram = v2_machine_ram(h->m, load, total);
    if (ram == NULL || v2_exe_load(file, file_size, &info, load, ram, total) != V2_EXE_OK) {
        free(file);
        return DOS_EEXEC;
    }
    free(file);
    if (!insert_block(h, start, end, current_psp(h))) {
        return DOS_ENOMEM;
    }

    p = &h->process[h->process_count++];
    memset(p, 0, sizeof *p);
    p->psp = start;
    p->entry = load + (info.entry - info.base);
    p->program_end = load + total;
    p->block_end = end;
    p->environment = environment != 0 ? environment : HLE_ENVIRONMENT;
    p->command_line = start + 0xE0;
    program = known_program(path);
    snprintf(p->name, sizeof p->name, "%s", program != NULL ? program->name : path);

    /* Process information block. */
    for (uint32_t offset = 16; offset < DOS_PSP_SIZE; offset += 4) {
        hle_write32(h, start + offset, 0);
    }
    hle_write32(h, start + 0x10, p->environment);
    hle_write32(h, start + 0x20, p->command_line);
    hle_write32(h, start + 0x30, load + info.text_size + info.data_size);
    hle_write32(h, start + 0x34, p->program_end);
    hle_write32(h, start + 0x38, end - 4);
    {
        char text[24];
        const size_t length = hle_read_string(h, command_line, text, sizeof text);

        hle_write8(h, p->command_line, command_line != 0 ? (uint8_t)text[0] : 0);
        for (size_t i = 0; command_line != 0 && i + 1 < length && i < 30; ++i) {
            hle_write8(h, p->command_line + 1 + (uint32_t)i, (uint8_t)text[i + 1]);
        }
    }
    {
        const char *drive_path = drive == 0 ? "A:\\" : "B:\\";
        const char *base = path;

        for (const char *c = path; *c != '\0'; ++c) {
            if (*c == '\\' || *c == '/' || *c == ':') {
                base = c + 1;
            }
        }
        for (uint32_t i = 0; drive_path[i] != '\0'; ++i) {
            hle_write8(h, start + 0x80 + i, (uint8_t)drive_path[i]);
        }
        for (uint32_t i = 0; base[i] != '\0' && i < 23; ++i) {
            hle_write8(h, start + 0xC4 + i, (uint8_t)toupper((unsigned char)base[i]));
        }
    }

    V2_LOGI(LOG_TAG,
            "%s loaded: %s program, text $%06X-$%06X, data %u, bss %u, entry $%06X, "
            "memory $%06X-$%06X",
            p->name, v2_exe_format_name(info.format), load, load + info.text_size, info.data_size,
            info.bss_size, p->entry, start, end);
    hle_program_loaded(h, p->name, load, info.text_size + info.data_size,
                       program != NULL && info.format == V2_EXE_X ? program->analysis_base : load,
                       program != NULL ? file_crc : 0);
    *out = p;
    return 0;
}

/* Starts a loaded process in user mode, with the system stack ssp. */
static void start_process(v2_hle *h, const dos_process *p, uint32_t ssp)
{
    v2_m68k_cpu *cpu = cpu_of(h);
    const uint32_t usp = p->block_end - 4;

    v2_m68k_set_sr(cpu, (uint16_t)(cpu->sr | V2_SR_S));
    memset(cpu->d, 0, sizeof cpu->d);
    cpu->a[0] = p->psp;
    cpu->a[1] = p->program_end;
    cpu->a[2] = p->command_line;
    cpu->a[3] = p->environment;
    cpu->a[4] = p->entry;
    cpu->a[5] = 0;
    cpu->a[6] = 0;
    cpu->a[7] = ssp;
    hle_write32(h, usp, HLE_PROCESS_EXIT); /* a top-level RTS ends the program */
    cpu->usp = usp;
    v2_m68k_set_sr(cpu, 0x0000);
    cpu->pc = p->entry;
}

static void end_process(v2_hle *h, uint32_t code, bool keep, uint32_t keep_size, const char *how)
{
    v2_m68k_cpu *cpu = cpu_of(h);
    dos_process *p = current_process(h);
    char reason[160];

    if (p == NULL) {
        return;
    }
    if (h->process_count == 1) {
        snprintf(reason, sizeof reason, "the boot program %s ended (%s, code %u)", p->name, how,
                 (unsigned)code);
        V2_LOGI(LOG_TAG, "%s", reason);
        snprintf(h->stop_reason, sizeof h->stop_reason, "%s", reason);
        h->stopped = true;
        cpu->halted = true;
        return;
    }
    close_files_of(h, p->psp);
    {
        const int index = find_block(h, p->psp);

        if (keep) {
            if (index >= 0) {
                h->block[index].end = p->psp + DOS_PSP_SIZE + keep_size;
                write_headers(h);
            }
        } else {
            for (size_t i = h->block_count; i-- > 0;) {
                if (h->block[i].owner == p->psp) {
                    remove_block(h, i);
                }
            }
            if (index >= 0) {
                const int again = find_block(h, p->psp);

                if (again >= 0) {
                    remove_block(h, (size_t)again);
                }
            }
        }
    }
    V2_LOGI(LOG_TAG, "%s ended (%s, code %u)%s; back to %s at $%06X", p->name, how, (unsigned)code,
            keep ? ", staying resident" : "",
            h->process_count >= 2 ? h->process[h->process_count - 2].name : "?",
            (unsigned)hle_return_site(h, p->return_pc));

    /*
     * Human68k does not give the parent its registers back: D1-D7 and A0-A6
     * are "destroyed" by _EXEC (DOS call reference) and hold what the child
     * left in them. The translated version of the game relies on it: its
     * loader enters VAL1 with the registers left by SND_XDRV, whose A2 still
     * points to an empty command line (VAL1 reads its starting act there).
     */
    V2_LOGD(LOG_TAG, "registers left by %s: A0 $%06X A1 $%06X A2 $%06X A3 $%06X A4 $%06X", p->name,
            cpu->a[0], cpu->a[1], cpu->a[2], cpu->a[3], cpu->a[4]);
    v2_m68k_set_sr(cpu, (uint16_t)(cpu->sr | V2_SR_S));
    cpu->d[0] = code;
    cpu->a[7] = p->ssp;
    cpu->usp = p->usp;
    v2_m68k_set_sr(cpu, p->sr);
    cpu->pc = p->return_pc;
    --h->process_count;
}

void dos_exit_process(v2_hle *h, unsigned code)
{
    end_process(h, code, false, 0, "return from its entry point");
}

static bool dos_exec(v2_hle *h, uint32_t args, uint32_t *result)
{
    v2_m68k_cpu *cpu = cpu_of(h);
    const unsigned mode = hle_read16(h, args);
    const uint32_t file = hle_read32(h, args + 2);
    const uint32_t command_line = hle_read32(h, args + 6);
    const uint32_t environment = hle_read32(h, args + 10);
    const uint32_t frame = cpu->a[7];
    dos_process *child = NULL;
    char name[128];
    int status;

    hle_read_string(h, file, name, sizeof name);
    V2_LOGI(LOG_TAG, "%s: _EXEC mode %u \"%s\"", current_name(h), mode, name);
    if (mode != 0) {
        V2_LOGW(LOG_TAG, "_EXEC mode %u is not supported", mode);
        *result = (uint32_t)DOS_EPARAM;
        return true;
    }
    status = load_process(h, name, command_line, environment, &child);
    if (status < 0) {
        V2_LOGW(LOG_TAG, "_EXEC \"%s\" failed: error %d", name, status);
        *result = (uint32_t)status;
        return true;
    }
    child->usp = cpu->usp;
    child->sr = hle_read16(h, frame);
    child->return_pc = hle_read32(h, frame + 2) + 2;
    child->ssp = frame + 6;
    start_process(h, child, child->ssp);
    return false;
}

bool dos_start_boot_program(v2_hle *h, const char *path)
{
    dos_process *p = NULL;
    const int status = load_process(h, path, 0, HLE_ENVIRONMENT, &p);

    if (status < 0) {
        V2_LOGE(LOG_TAG, "cannot load the boot program %s: error %d", path, status);
        return false;
    }
    start_process(h, p, HLE_SYSTEM_STACK);
    V2_LOGI(LOG_TAG, "%s started at $%06X", p->name, p->entry);
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * Dispatch
 */

static void log_unimplemented(v2_hle *h, unsigned number, uint32_t args)
{
    const char *name = v2_dos_name(number);

    if (h->dos_logged[number]) {
        return;
    }
    h->dos_logged[number] = 1;
    V2_LOGW(LOG_TAG, "not implemented: DOS $FF%02X %s from %s, arguments $%08X $%08X", number,
            name != NULL ? name : "(unknown)", current_name(h), hle_read32(h, args),
            hle_read32(h, args + 4));
}

bool dos_call(v2_hle *h, unsigned number, uint32_t args, uint32_t *result)
{
    v2_m68k_cpu *cpu = cpu_of(h);

    *result = 0;
    switch (number) {
    case 0x00: /* _EXIT */
        end_process(h, 0, false, 0, "_EXIT");
        return false;
    case 0x09: { /* _PRINT */
        char text[256];

        hle_read_string(h, hle_read32(h, args), text, sizeof text);
        log_output(h, "_PRINT", text);
        return true;
    }
    case 0x0E: /* _CHGDRV */
        if (hle_read16(h, args) < V2_FDD_DRIVES) {
            h->current_drive = hle_read16(h, args);
        }
        *result = V2_FDD_DRIVES;
        return true;
    case 0x19: /* _CURDRV */
        *result = h->current_drive;
        return true;
    case 0x1F: /* _ALLCLOSE */
        close_files_of(h, current_psp(h));
        return true;
    case 0x20: { /* _SUPER */
        const uint32_t frame = cpu->a[7];

        hle_super(h, hle_read32(h, args), hle_read32(h, frame + 2) + 2);
        return false;
    }
    case 0x25: { /* _INTVCS */
        const unsigned vector = hle_read16(h, args);
        const uint32_t handler = hle_read32(h, args + 2);
        uint32_t slot;

        if (vector < 0x100) {
            slot = vector * 4u;
        } else if (vector < 0x200) {
            slot = HLE_IOCS_TABLE + (vector - 0x100u) * 4u;
        } else {
            log_unimplemented(h, number, args);
            *result = (uint32_t)DOS_EPARAM;
            return true;
        }
        *result = hle_read32(h, slot);
        hle_write32(h, slot, handler);
        return true;
    }
    case 0x30: /* _VERNUM: Human68k 1.01 */
        *result = 0x36380101u;
        return true;
    case 0x31: /* _KEEPPR */
        end_process(h, hle_read16(h, args + 4), true, hle_read32(h, args), "_KEEPPR");
        return false;
    case 0x3C: { /* _CREATE */
        char name[128];

        hle_read_string(h, hle_read32(h, args), name, sizeof name);
        V2_LOGW(LOG_TAG, "%s: _CREATE \"%s\" is not supported (files are read-only)",
                current_name(h), name);
        *result = (uint32_t)((isalpha((unsigned char)name[0]) && name[1] == ':' &&
                              toupper((unsigned char)name[0]) - 'A' >= V2_FDD_DRIVES)
                                 ? DOS_EDRIVE
                                 : DOS_EWRITE);
        return true;
    }
    case 0x3D: /* _OPEN */
        if ((hle_read16(h, args + 4) & 3u) == 0 && !open_time(h, number, hle_read32(h, args), false)) {
            return false; /* reading the directory */
        }
        *result = dos_open(h, hle_read32(h, args), hle_read16(h, args + 4));
        return true;
    case 0x3E: { /* _CLOSE */
        const unsigned handle = hle_read16(h, args);
        dos_file *f = file_of(h, handle);

        if (f != NULL) {
            V2_LOGI(LOG_TAG, "%s: _CLOSE handle %u (\"%s\")", current_name(h), handle, f->name);
            close_file(f);
        } else if (handle >= DOS_FIRST_FILE) {
            *result = (uint32_t)DOS_EBADF;
        }
        return true;
    }
    case 0x3F: /* _READ */
        if (!read_time(h, hle_read16(h, args), hle_read32(h, args + 6))) {
            return false; /* reading the sectors */
        }
        *result =
            dos_read(h, hle_read16(h, args), hle_read32(h, args + 2), hle_read32(h, args + 6));
        return true;
    case 0x40: /* _WRITE */
        *result =
            dos_write(h, hle_read16(h, args), hle_read32(h, args + 2), hle_read32(h, args + 6));
        return true;
    case 0x42: /* _SEEK */
        *result = dos_seek(h, hle_read16(h, args), (int32_t)hle_read32(h, args + 2),
                           hle_read16(h, args + 6));
        return true;
    case 0x48: /* _MALLOC */
        *result = dos_malloc(h, hle_read32(h, args));
        V2_LOGI(LOG_TAG, "%s: _MALLOC $%X -> $%08X", current_name(h), hle_read32(h, args), *result);
        return true;
    case 0x49: /* _MFREE */
        *result = dos_mfree(h, hle_read32(h, args));
        return true;
    case 0x4A: /* _SETBLOCK */
        *result = dos_setblock(h, hle_read32(h, args), hle_read32(h, args + 4));
        V2_LOGI(LOG_TAG, "%s: _SETBLOCK $%06X size $%X -> $%08X", current_name(h),
                hle_read32(h, args), hle_read32(h, args + 4), *result);
        return true;
    case 0x4B: /* _EXEC */
        if (hle_read16(h, args) == 0 && !open_time(h, number, hle_read32(h, args + 2), true)) {
            return false; /* loading the program */
        }
        return dos_exec(h, args, result);
    case 0x4C: /* _EXIT2 */
        end_process(h, hle_read16(h, args), false, 0, "_EXIT2");
        return false;
    default:
        log_unimplemented(h, number, args);
        *result = (uint32_t)DOS_EFUNCTION;
        return true;
    }
}

void dos_init(v2_hle *h)
{
    static const char environment[] = "path=A:\\";

    memset(h->block, 0, sizeof h->block);
    h->block_count = 0;
    h->memory_end = h->m->ram_size;
    h->process_count = 0;
    memset(h->file, 0, sizeof h->file);
    for (int i = 0; i < DOS_FIRST_FILE; ++i) {
        h->file[i].used = false;
    }
    h->current_drive = 0;
    hle_write32(h, HLE_ENVIRONMENT, HLE_ENVIRONMENT_SIZE);
    for (uint32_t i = 0; i < sizeof environment; ++i) {
        hle_write8(h, HLE_ENVIRONMENT + 4 + i, (uint8_t)environment[i]);
    }
    hle_write8(h, HLE_ENVIRONMENT + 4 + (uint32_t)sizeof environment, 0);
}

void dos_shutdown(v2_hle *h)
{
    close_files_of(h, 0);
}
