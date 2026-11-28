/*
 * Tests of the system software: sector reads, graphic pages, start options of
 * the game's programs. The disks are small images in memory; no program is
 * booted.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "base/log.h"
#include "hle/hle.h"
#include "hle/hle_internal.h"
#include "machine/machine.h"
#include "test.h"

enum { TEST_DISK_SECTORS = 32 };

static uint8_t sector_byte(unsigned sector, unsigned offset)
{
    return (uint8_t)(sector * 7u + offset * 3u + 1u);
}

typedef struct hle_fixture {
    v2_machine machine;
    v2_disk_set set;
    uint8_t images[2][TEST_DISK_SECTORS * 1024];
    v2_hle *hle;
} hle_fixture;

static bool fixture_open(hle_fixture *f)
{
    memset(&f->set, 0, sizeof f->set);
    f->set.count = 2;
    for (unsigned i = 0; i < 2; ++i) {
        f->set.disks[i].number = i + 1;
        f->set.disks[i].mounted = true;
        f->set.disks[i].image.data = f->images[i];
        f->set.disks[i].image.size = sizeof f->images[i];
        for (unsigned s = 0; s < TEST_DISK_SECTORS; ++s) {
            for (unsigned o = 0; o < 1024; ++o) {
                f->images[i][s * 1024 + o] = sector_byte(s + 100u * i, o);
            }
        }
    }
    if (!v2_machine_create(&f->machine, 2u * 1024u * 1024u)) {
        return false;
    }
    f->hle = v2_hle_create(&f->machine, &f->set, "");
    if (f->hle == NULL) {
        v2_machine_destroy(&f->machine);
        return false;
    }
    v2_hle_set_fast_disk(f->hle, true);
    return true;
}

static void fixture_close(hle_fixture *f)
{
    v2_hle_destroy(f->hle);
    v2_machine_destroy(&f->machine);
}

/* _B_READ brings whole sectors into memory, whatever D3 asks for. */
static void test_sector_reads(hle_fixture *f)
{
    v2_m68k_cpu *cpu = &f->machine.cpu;
    uint8_t *ram = f->machine.ram;

    memset(ram + 0x1000, 0xEE, 4096);
    cpu->d[1] = 0x9070;     /* 2HD drive 0 */
    cpu->d[2] = 0x03000102; /* 1024-byte sectors, track 0, head 1, sector 2: sector 9 */
    cpu->d[3] = 79;         /* what the game's file reader asks for an 80-byte file end */
    cpu->a[1] = 0x1000;
    CHECK(iocs_call(f->hle, 0x46));
    CHECK(cpu->d[0] == 0);
    CHECK(ram[0x1000] == sector_byte(9, 0));
    CHECK(ram[0x1000 + 79] == sector_byte(9, 79)); /* the byte past D3, which the game uses */
    CHECK(ram[0x1000 + 1023] == sector_byte(9, 1023));
    CHECK(ram[0x1000 + 1024] == 0xEE);

    /* 1025 bytes: two whole sectors. */
    cpu->d[3] = 1025;
    CHECK(iocs_call(f->hle, 0x46));
    CHECK(ram[0x1000 + 1024] == sector_byte(10, 0));
    CHECK(ram[0x1000 + 2047] == sector_byte(10, 1023));
    CHECK(ram[0x1000 + 2048] == 0xEE);

    /* Drive 1 holds disk 2. */
    cpu->d[1] = 0x9170;
    cpu->d[2] = 0x03000001;
    cpu->d[3] = 1024;
    CHECK(iocs_call(f->hle, 0x46));
    CHECK(ram[0x1000] == sector_byte(100, 0));

    /* A partial write keeps the end of the sector on the disk. */
    memset(ram + 0x3000, 0x5A, 16);
    cpu->d[1] = 0x9070;
    cpu->d[2] = 0x03000001;
    cpu->d[3] = 16;
    cpu->a[1] = 0x3000;
    CHECK(iocs_call(f->hle, 0x45));
    CHECK(f->images[0][15] == 0x5A && f->images[0][16] == sector_byte(0, 16));
}

/* _HOME call: pages in D1, position in D2 and D3. */
static void home(hle_fixture *f, uint32_t pages, uint16_t x, uint16_t y)
{
    v2_m68k_cpu *cpu = &f->machine.cpu;

    cpu->d[1] = pages;
    cpu->d[2] = x;
    cpu->d[3] = y;
    CHECK(iocs_call(f->hle, 0xB3));
}

/*
 * _HOME and _VPAGE address the pages of the current colour mode: a 256-colour
 * page is two planes, each with its scroll registers (the opening of the game
 * scrolls its page 1 this way).
 */
static void test_graphic_pages(hle_fixture *f)
{
    v2_machine *m = &f->machine;

    v2_bus_write16(m, 0xE82400, 1); /* 256 colours */
    home(f, 2, 0, 256);
    CHECK(m->crtc[12] == 0 && m->crtc[13] == 0 && m->crtc[14] == 0 && m->crtc[15] == 0);
    CHECK(m->crtc[16] == 0 && m->crtc[17] == 256 && m->crtc[18] == 0 && m->crtc[19] == 256);
    home(f, 1, 8, 16);
    CHECK(m->crtc[12] == 8 && m->crtc[13] == 16 && m->crtc[14] == 8 && m->crtc[15] == 16);
    CHECK(m->crtc[17] == 256);
    m->cpu.d[1] = 2;
    CHECK(iocs_call(f->hle, 0xB2));
    CHECK((m->vc[2] & 0x0F) == 0x0C);

    v2_bus_write16(m, 0xE82400, 0); /* 16 colours: one plane per page */
    home(f, 2, 1, 2);
    CHECK(m->crtc[14] == 1 && m->crtc[15] == 2 && m->crtc[12] == 8 && m->crtc[16] == 0);

    v2_bus_write16(m, 0xE82400, 3); /* 65536 colours: one page of four planes */
    home(f, 1, 5, 6);
    CHECK(m->crtc[12] == 5 && m->crtc[15] == 6 && m->crtc[16] == 5 && m->crtc[19] == 6);
}

/* Code of VAL1 and GLANG that the start options look for. */
static void put_bytes(hle_fixture *f, uint32_t address, const uint8_t *bytes, size_t size)
{
    memcpy(f->machine.ram + address, bytes, size);
}

static void put_start_code(hle_fixture *f)
{
    static const uint8_t read_char[20] = {0xB5, 0xFC, 0x00, 0x00, 0x00, 0x00, 0x67,
                                          0x0C, 0x30, 0x12, 0xC0, 0x7C, 0x00, 0xFF,
                                          0x33, 0xC0, 0x00, 0x09, 0x81, 0x3A};
    static const uint8_t key_tests[16] = {0x61, 0x00, 0x17, 0x2C, 0x4A, 0x40, 0x67, 0x32,
                                          0x61, 0x00, 0x02, 0x1A, 0x4A, 0x40, 0x67, 0x2A};
    static const uint8_t to_stage[22] = {0x4A, 0x79, 0x00, 0x09, 0x75, 0xE2, 0x66, 0x2C,
                                         0x33, 0xFC, 0x00, 0x01, 0x00, 0x09, 0x75, 0xE2,
                                         0x30, 0x39, 0x00, 0x09, 0x81, 0x3A};
    static const uint8_t glang[42] = {
        0x33, 0xFC, 0x00, 0x00, 0x00, 0x04, 0xA2, 0xD4, 0x61, 0x00, 0x2B, 0xE4, 0x4E, 0xB9,
        0x00, 0x04, 0x91, 0xF4, 0x61, 0x00, 0x2B, 0xF0, 0x4A, 0x79, 0x00, 0x04, 0xE5, 0xC6,
        0x66, 0x20, 0x32, 0x3C, 0x00, 0x0C, 0x70, 0x04, 0x4E, 0x4F, 0x08, 0x00, 0x00, 0x07};

    put_bytes(f, 0x080152, read_char, sizeof read_char);
    put_bytes(f, 0x0801A2, key_tests, sizeof key_tests);
    put_bytes(f, 0x08016C, to_stage, sizeof to_stage);
    put_bytes(f, 0x040240, glang, sizeof glang);
}

/* Boots (nothing to start on these disks: the watchers stay) and runs one instruction at pc. */
static void reach(hle_fixture *f, uint32_t pc)
{
    v2_m68k_cpu *cpu = &f->machine.cpu;

    cpu->halted = false;
    cpu->stopped = false;
    cpu->pc = pc;
    cpu->sr = 0x2700;
    cpu->a[7] = 0x10000;
    v2_m68k_run(cpu, 1);
}

static uint8_t bitsns(hle_fixture *f, unsigned group)
{
    f->machine.cpu.d[1] = group;
    iocs_call(f->hle, 0x04);
    return (uint8_t)f->machine.cpu.d[0];
}

static void test_start_options(void)
{
    hle_fixture *f = calloc(1, sizeof *f);
    v2_hle_start start;

    CHECK(!v2_hle_stage_startable(0) && v2_hle_stage_startable(1) && v2_hle_stage_startable(9));
    CHECK(!v2_hle_stage_startable(10) && !v2_hle_stage_startable(12));
    CHECK(v2_hle_stage_startable(13) && v2_hle_stage_startable(16));
    CHECK(!v2_hle_stage_startable(17) && !v2_hle_stage_startable(21));
    if (f == NULL) {
        return;
    }

    /* Stage 13: the command-line character "D" where VAL1 keeps it. */
    if (fixture_open(f)) {
        memset(&start, 0, sizeof start);
        start.stage = 13;
        v2_hle_set_start(f->hle, &start);
        v2_hle_boot(f->hle);
        put_start_code(f);
        reach(f, 0x0801A2);
        CHECK(f->machine.ram[0x09813A] == 0x00 && f->machine.ram[0x09813B] == 'D');
        CHECK(bitsns(f, 0x0E) == 0); /* no key held */
        fixture_close(f);
    }

    /* Developer menu: SHIFT and W read as held until both tests are done. */
    if (fixture_open(f)) {
        memset(&start, 0, sizeof start);
        start.developer_menu = true;
        v2_hle_set_start(f->hle, &start);
        v2_hle_boot(f->hle);
        put_start_code(f);
        reach(f, 0x0801A2);
        CHECK((bitsns(f, 0x0E) & 0x0F) == 0x01);
        CHECK((bitsns(f, 0x02) & 0x0F) == 0x04);
        CHECK(f->machine.ram[0x09813B] == 0x00);
        reach(f, 0x0801AE);
        CHECK(bitsns(f, 0x0E) == 0 && bitsns(f, 0x02) == 0);
        fixture_close(f);
    }

    /* Music mode: F5 held while GLANG reads the keys; ignored when the code differs. */
    if (fixture_open(f)) {
        memset(&start, 0, sizeof start);
        start.music_mode = true;
        v2_hle_set_start(f->hle, &start);
        v2_hle_boot(f->hle);
        put_start_code(f);
        reach(f, 0x040240);
        CHECK(bitsns(f, 0x0C) == 0x80);
        reach(f, 0x04028E);
        CHECK(bitsns(f, 0x0C) == 0);
        fixture_close(f);
    }
    if (fixture_open(f)) {
        memset(&start, 0, sizeof start);
        start.skip_opening = true;
        v2_hle_set_start(f->hle, &start);
        v2_hle_boot(f->hle);
        put_start_code(f);
        f->machine.ram[0x040241] = 0xFD; /* not GLANG's code */
        reach(f, 0x040240);
        CHECK(bitsns(f, 0x03) == 0);
        fixture_close(f);
    }
    free(f);
}

void test_hle(void)
{
    const v2_log_level level = v2_log_get_level();
    hle_fixture *f = calloc(1, sizeof *f);

    v2_log_set_level(V2_LOG_OFF);
    if (f != NULL && fixture_open(f)) {
        test_sector_reads(f);
        test_graphic_pages(f);
        fixture_close(f);
    } else {
        CHECK(!"cannot build the test machine");
    }
    free(f);
    test_start_options();
    v2_log_set_level(level);
}
