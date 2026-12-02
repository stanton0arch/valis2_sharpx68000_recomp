/*
 * Tests of the emulated machine: MFP, memory map, video memory modes, raster
 * timing, timed devices, and the virtual floppy drives.
 */
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"
#include "base/log.h"
#include "hle/fdd.h"
#include "machine/machine.h"
#include "machine/mfp.h"
#include "test.h"

static void test_mfp_timers(void)
{
    v2_mfp mfp;

    v2_mfp_reset(&mfp, 0xFF);
    v2_mfp_write(&mfp, V2_MFP_VR, 0x40);
    /* Timer D: prescaler 200, count 10: one timeout every 2000 clock ticks. */
    v2_mfp_write(&mfp, V2_MFP_TDDR, 10);
    v2_mfp_write(&mfp, V2_MFP_TCDCR, 0x07);
    v2_mfp_write(&mfp, V2_MFP_IERB, 0x10);
    v2_mfp_write(&mfp, V2_MFP_IMRB, 0x10);
    v2_mfp_advance(&mfp, 1999);
    CHECK(!v2_mfp_irq(&mfp));
    v2_mfp_advance(&mfp, 1);
    CHECK(v2_mfp_irq(&mfp));
    CHECK(v2_mfp_acknowledge(&mfp) == 0x44);
    CHECK(!v2_mfp_irq(&mfp));
    CHECK(v2_mfp_acknowledge(&mfp) == -1);
    v2_mfp_advance(&mfp, 4000);
    CHECK(v2_mfp_irq(&mfp)); /* two timeouts, one pending request */
    CHECK(v2_mfp_acknowledge(&mfp) == 0x44);
    /* Masked: the request stays pending but is not presented. */
    v2_mfp_write(&mfp, V2_MFP_IMRB, 0x00);
    v2_mfp_advance(&mfp, 2000);
    CHECK(!v2_mfp_irq(&mfp));
    CHECK((v2_mfp_read(&mfp, V2_MFP_IPRB) & 0x10) != 0);
    /* Disabling the channel drops the request. */
    v2_mfp_write(&mfp, V2_MFP_IERB, 0x00);
    CHECK((v2_mfp_read(&mfp, V2_MFP_IPRB) & 0x10) == 0);
}

static void test_mfp_gpip(void)
{
    v2_mfp mfp;

    v2_mfp_reset(&mfp, 0xFF);
    v2_mfp_write(&mfp, V2_MFP_VR, 0x40);
    v2_mfp_write(&mfp, V2_MFP_IERB, 0x40); /* GPIP4 (V-DISP), channel 6 */
    v2_mfp_write(&mfp, V2_MFP_IMRB, 0x40);
    v2_mfp_set_gpip(&mfp, 0xFF);
    CHECK(!v2_mfp_irq(&mfp));
    v2_mfp_set_gpip(&mfp, 0xEF); /* falling edge, AER bit clear */
    CHECK(v2_mfp_irq(&mfp));
    CHECK(v2_mfp_acknowledge(&mfp) == 0x46);
    v2_mfp_set_gpip(&mfp, 0xFF); /* rising edge: not active */
    CHECK(!v2_mfp_irq(&mfp));
    CHECK((v2_mfp_read(&mfp, V2_MFP_GPIP) & 0x10) != 0);

    /* Timer A counting V-DISP edges: an interrupt every second frame. */
    v2_mfp_write(&mfp, V2_MFP_TADR, 2);
    v2_mfp_write(&mfp, V2_MFP_TACR, 0x08);
    v2_mfp_write(&mfp, V2_MFP_IERA, 0x20);
    v2_mfp_write(&mfp, V2_MFP_IMRA, 0x20);
    v2_mfp_set_gpip(&mfp, 0xEF);
    CHECK(v2_mfp_acknowledge(&mfp) == 0x46); /* the GPIP4 channel itself */
    CHECK(!v2_mfp_irq(&mfp));
    v2_mfp_set_gpip(&mfp, 0xFF);
    v2_mfp_set_gpip(&mfp, 0xEF);
    /* Both pending: timer A (channel 13) comes before GPIP4 (channel 6). */
    CHECK(v2_mfp_acknowledge(&mfp) == 0x4D);
    CHECK(v2_mfp_acknowledge(&mfp) == 0x46);

    /* Software end of interrupt: the channel in service holds lower ones back. */
    v2_mfp_write(&mfp, V2_MFP_VR, 0x48);
    v2_mfp_set_gpip(&mfp, 0xFF);
    v2_mfp_set_gpip(&mfp, 0xEF);
    v2_mfp_set_gpip(&mfp, 0xFF);
    v2_mfp_set_gpip(&mfp, 0xEF);
    CHECK(v2_mfp_acknowledge(&mfp) == 0x4D);
    CHECK((v2_mfp_read(&mfp, V2_MFP_ISRA) & 0x20) != 0);
    CHECK(!v2_mfp_irq(&mfp)); /* GPIP4 pending but below timer A in service */
    v2_mfp_write(&mfp, V2_MFP_ISRA, 0xDF);
    CHECK(v2_mfp_irq(&mfp));
    CHECK(v2_mfp_acknowledge(&mfp) == 0x46);
}

static void test_memory_map(v2_machine *m)
{
    v2_bus_write16(m, 0x1000, 0xBEEF);
    CHECK(v2_bus_read16(m, 0x1000) == 0xBEEF);
    CHECK(v2_bus_read8(m, 0x1001) == 0xEF);
    v2_bus_write32(m, 0x2000, 0x12345678);
    CHECK(v2_bus_read32(m, 0x2000) == 0x12345678u);
    CHECK(v2_machine_ram(m, 0x2000, 4) != NULL);
    CHECK(v2_machine_ram(m, m->ram_size - 2, 4) == NULL);
    CHECK(v2_bus_read16(m, 0x300000) == 0xFFFF); /* above the 1 MiB of RAM */

    /* 256 colours: page 0 in the low byte, page 1 in the high byte. */
    v2_bus_write16(m, 0xE80028, 0x0100);
    v2_bus_write16(m, 0xC00002, 0x12CD);
    v2_bus_write16(m, 0xC80002, 0x00AB);
    CHECK(m->gvram[1] == 0xABCD);
    CHECK(v2_bus_read16(m, 0xC00002) == 0x00CD);
    CHECK(v2_bus_read16(m, 0xC80002) == 0x00AB);
    /* 16 colours: four pages in the nibbles. */
    v2_bus_write16(m, 0xE80028, 0x0000);
    v2_bus_write16(m, 0xD80004, 0x0007);
    CHECK(m->gvram[2] == 0x7000);
    CHECK(v2_bus_read16(m, 0xD80004) == 0x0007);
    CHECK(v2_bus_read16(m, 0xC00004) == 0x0000);
    /* 65536 colours: one page, whole words, byte lanes. */
    v2_bus_write16(m, 0xE80028, 0x0300);
    v2_bus_write16(m, 0xC00006, 0x1234);
    v2_bus_write8(m, 0xC00007, 0x99);
    CHECK(m->gvram[3] == 0x1299);

    /* Text VRAM: simultaneous write to planes 0 and 1, then a bit mask. */
    v2_bus_write16(m, 0xE8002A, 0x0130);
    v2_bus_write16(m, 0xE00010, 0xA5A5);
    CHECK(v2_bus_read16(m, 0xE00010) == 0xA5A5);
    CHECK(v2_bus_read16(m, 0xE20010) == 0xA5A5);
    CHECK(v2_bus_read16(m, 0xE40010) == 0x0000);
    v2_bus_write16(m, 0xE8002A, 0x0200);
    v2_bus_write16(m, 0xE8002E, 0xFF00);
    v2_bus_write16(m, 0xE40020, 0xFFFF);
    CHECK(v2_bus_read16(m, 0xE40020) == 0x00FF);
    v2_bus_write16(m, 0xE8002A, 0x0000);

    /* Palette and video controller registers (mirrored over 256 bytes). */
    v2_bus_write16(m, 0xE82002, 0x07C0);
    CHECK(v2_bus_read16(m, 0xE82002) == 0x07C0);
    v2_bus_write16(m, 0xE82610, 0x0021);
    CHECK(v2_bus_read16(m, 0xE82600) == 0x0021);
}

static void test_timing(v2_machine *m)
{
    uint64_t start;

    /*
     * Line length from R00 and the dot clock: 768 dots (R20 = $16), R00 = $89, at
     * 69.552 MHz / 2 is 31.50 kHz; with 568 lines (R04 = $237), 55.46 Hz.
     */
    v2_bus_write16(m, 0xE80028, 0x0316);
    CHECK((int)(v2_machine_frame_rate(m) * 100.0 + 0.5) == 5546);
    /* 15.98 kHz: 512 dots, R00 = $4B, at 38.864 MHz / 4: half as fast. */
    v2_bus_write16(m, 0xE80000, 0x004B);
    v2_bus_write16(m, 0xE80028, 0x0305);
    CHECK((int)(v2_machine_frame_rate(m) * 100.0 + 0.5) == 2813);
    /* 31.50 kHz again: 512 dots, R00 = $5B, at 69.552 MHz / 3. */
    v2_bus_write16(m, 0xE80000, 0x005B);
    v2_bus_write16(m, 0xE80028, 0x0315);
    CHECK((int)(v2_machine_frame_rate(m) * 100.0 + 0.5) == 5546);
    CHECK(m->raster.line_cycles_x256 / 256u == 317u);
    /* OPM timer A at its shortest period (64 clock ticks), IRQ enabled. */
    v2_bus_write8(m, 0xE90001, 0x10);
    v2_bus_write8(m, 0xE90003, 0xFF);
    v2_bus_write8(m, 0xE90001, 0x11);
    v2_bus_write8(m, 0xE90003, 0x03);
    v2_bus_write8(m, 0xE90001, 0x14);
    v2_bus_write8(m, 0xE90003, 0x05);
    /* DMAC channel 3: 100 bytes at the 15.6 kHz ADPCM rate, interrupt on completion. */
    v2_bus_write16(m, 0xE840CA, 100);
    v2_bus_write8(m, 0xE840C7, 0x88);
    CHECK((v2_bus_read8(m, 0xE840C0) & 0x08) != 0); /* active */
    /* V-DISP interrupt enabled in the MFP (the CPU keeps interrupts masked). */
    v2_bus_write8(m, 0xE88017, 0x40);
    v2_bus_write8(m, 0xE88009, 0x40);
    v2_bus_write8(m, 0xE88015, 0x40);

    start = m->cpu.cycles;
    m->cpu.pc = 0x1000; /* zeroed RAM: ori.b #0,d0 over and over */
    CHECK(v2_machine_run_frame(m));
    CHECK(m->raster.frame == 1);
    CHECK(m->cpu.cycles - start > 170000 && m->cpu.cycles - start < 190000);
    CHECK((v2_bus_read8(m, 0xE90003) & 0x01) != 0);    /* OPM timer A overflowed */
    CHECK((v2_bus_read8(m, 0xE88001) & 0x08) == 0);    /* OPM IRQ on GPIP3, active low */
    CHECK((v2_bus_read8(m, 0xE840C0) & 0x88) == 0x80); /* complete, no longer active */
    CHECK((m->mfp.ipr & 0x40) != 0);                   /* V-DISP request pending */
    CHECK(m->cpu.irq_level == 6);
    /* Acknowledging the DMAC (writing 1 to CSR bit 7) leaves only the MFP request. */
    v2_bus_write8(m, 0xE840C0, 0xFF);
    v2_bus_write8(m, 0xE8800D, 0x00); /* clear the MFP pending bits */
    v2_machine_update_irq(m);
    CHECK(m->cpu.irq_level == 0);
}

/* Access times: 1 ms per command plus 37 ms per sector, nothing in instant mode. */
static void test_floppy_timing(void)
{
    static v2_fdd fdd;

    memset(&fdd, 0, sizeof fdd);
    CHECK(v2_fdd_access(&fdd, 0, 1, 1000) == 1000u + 10000u + 370000u);
    CHECK(v2_fdd_access(&fdd, 1, 8, 0) == 10000u + 8u * 370000u);
    CHECK(v2_fdd_access(&fdd, 0, 0, 50) == 50u + 10000u);
    CHECK(v2_fdd_access(&fdd, 2, 4, 50) == 50u); /* no such drive */
    CHECK(fdd.commands == 3 && fdd.busy_cycles == 380000u + 2970000u + 10000u);
    fdd.instant = true;
    CHECK(v2_fdd_access(&fdd, 0, 16, 1234) == 1234u);
    CHECK(fdd.commands == 3);
}

static void test_floppy_drives(void)
{
    static v2_disk_set set;
    static uint8_t images[3][16 * 1024];
    v2_fdd fdd;
    uint8_t sector[1024];

    memset(&set, 0, sizeof set);
    set.count = 3;
    for (unsigned i = 0; i < 3; ++i) {
        set.disks[i].number = i + 1;
        set.disks[i].mounted = true;
        set.disks[i].image.data = images[i];
        set.disks[i].image.size = sizeof images[i];
        memset(images[i], (int)(0x10 * (i + 1)), sizeof images[i]);
    }
    v2_fdd_init(&fdd, &set, "");
    CHECK(v2_fdd_disk(&fdd, 0) == 1);
    CHECK(v2_fdd_disk(&fdd, 1) == 2);
    CHECK(v2_fdd_status(&fdd, 1) == V2_FDD_STATUS_INSERTED);

    /* Eject without a request: the next disk not in the other drive. */
    v2_fdd_eject(&fdd, 1, 0);
    CHECK(!v2_fdd_read(&fdd, 1, 0, 1, sector));
    CHECK((v2_fdd_status(&fdd, 1) & V2_FDD_STATUS_NOT_READY) != 0);
    CHECK(v2_fdd_status(&fdd, 1) == V2_FDD_STATUS_INSERTED);
    CHECK(v2_fdd_disk(&fdd, 1) == 3);
    /* Eject with a request. */
    v2_fdd_eject(&fdd, 1, 2);
    v2_fdd_status(&fdd, 1);
    CHECK(v2_fdd_disk(&fdd, 1) == 2);
    v2_fdd_eject(&fdd, 0, 0);
    v2_fdd_status(&fdd, 0);
    CHECK(v2_fdd_disk(&fdd, 0) == 3); /* disk 2 is in drive 1 */

    /* Sector access. */
    CHECK(v2_fdd_read(&fdd, 1, 4, 1, sector));
    CHECK(sector[0] == 0x20 && sector[1023] == 0x20);
    memset(sector, 0x5A, sizeof sector);
    CHECK(v2_fdd_write(&fdd, 1, 4, 1, sector));
    CHECK(images[1][4 * 1024] == 0x5A && images[1][5 * 1024 - 1] == 0x5A);
    CHECK(images[1][5 * 1024] == 0x20);
    CHECK(!v2_fdd_read(&fdd, 1, 16, 1, sector)); /* past the end of the image */
}

/* Written sectors are kept in the save directory and applied again on the next start. */
static void test_floppy_saves(void)
{
    static v2_disk_set set;
    static uint8_t images[2][16 * 1024];
    const char *dir = "fdd_save_test";
    v2_fdd fdd;
    uint8_t sector[1024];

    memset(&set, 0, sizeof set);
    set.count = 2;
    for (unsigned i = 0; i < 2; ++i) {
        set.disks[i].number = i + 1;
        set.disks[i].mounted = true;
        set.disks[i].image.data = images[i];
        set.disks[i].image.size = sizeof images[i];
        memset(images[i], 0x11, sizeof images[i]);
    }
    v2_fs_remove_file("fdd_save_test/disk2.sectors");
    v2_fdd_init(&fdd, &set, dir);
    memset(sector, 0xC3, sizeof sector);
    CHECK(v2_fdd_write(&fdd, 1, 0, 1, sector)); /* the boot sector, where the game saves */
    CHECK(v2_fs_is_file("fdd_save_test/disk2.sectors"));

    memset(images[1], 0x11, sizeof images[1]); /* a fresh copy of the image */
    v2_fdd_init(&fdd, &set, dir);
    CHECK(images[1][0] == 0xC3 && images[1][1023] == 0xC3);
    CHECK(images[1][1024] == 0x11);
    CHECK(images[0][0] == 0x11);
    v2_fs_remove_file("fdd_save_test/disk2.sectors");
    v2_fs_remove_dir(dir);
}

/* The state hash follows memory, registers and time; peek reads without side effects. */
static void test_state_hash(v2_machine *m)
{
    const uint32_t first = v2_machine_state_hash(m);
    uint8_t value = 0;

    CHECK(v2_machine_state_hash(m) == first);
    m->ram[0x12345] ^= 0x01;
    CHECK(v2_machine_state_hash(m) != first);
    m->ram[0x12345] ^= 0x01;
    CHECK(v2_machine_state_hash(m) == first);
    m->cpu.d[3] += 1;
    CHECK(v2_machine_state_hash(m) != first);
    m->cpu.d[3] -= 1;
    m->cpu.cycles += 4;
    CHECK(v2_machine_state_hash(m) != first);
    m->cpu.cycles -= 4;
    CHECK(v2_machine_state_hash(m) == first);

    m->ram[0x400] = 0xA5;
    CHECK(v2_machine_peek(m, 0x400, &value) && value == 0xA5);
    m->tvram[0x60001] = 0x3C; /* plane 3 */
    CHECK(v2_machine_peek(m, 0xE60001, &value) && value == 0x3C);
    m->sprite[0x8000] = 0x77;
    CHECK(v2_machine_peek(m, 0xEB8000, &value) && value == 0x77);
    CHECK(!v2_machine_peek(m, 0xE88001, &value)); /* I/O: never read for diagnosis */
    CHECK(!v2_machine_peek(m, 0x900000, &value)); /* past the end of the 1 MiB of RAM */
}

/* The machine's state written and read back over another machine: the very same machine. */
static void test_machine_state(void)
{
    v2_machine *a = calloc(1, sizeof *a);
    v2_machine *b = calloc(1, sizeof *b);
    v2_machine *small = calloc(1, sizeof *small);
    v2_blob blob;
    v2_blob_reader r;

    CHECK(a != NULL && b != NULL && small != NULL);
    if (a == NULL || b == NULL || small == NULL || !v2_machine_create(a, 2u << 20) ||
        !v2_machine_create(b, 2u << 20) || !v2_machine_create(small, 1u << 20)) {
        free(a);
        free(b);
        free(small);
        return;
    }
    for (uint32_t i = 0; i < a->ram_size; ++i) {
        a->ram[i] = (uint8_t)(i * 37u + (i >> 9));
    }
    a->gvram[12345] = 0xBEEF;
    a->tvram[0x60000] = 0x5A;
    a->sprite[0x400] = 0x11;
    a->palette[3] = 0x77;
    a->cpu.d[3] = 0x12345678u;
    a->cpu.a[6] = 0x00ABCDEFu;
    a->cpu.pc = 0x080ED2u;
    a->cpu.sr = 0x2700;
    a->cpu.cycles = 123456789u;
    a->crtc[20] = 0x0111;
    a->mfp.timer[3].counter = 42;
    a->mfp.ier = 0x1234;
    a->opm.reg[0x20] = 0xC7;
    a->adpcm.decoder.signal = -300;
    a->adpcm.decoder.step = 17;
    a->raster.frame = 4321;
    a->raster.line = 200;
    a->devices_time = 123456700u;

    v2_blob_init(&blob);
    CHECK(v2_machine_save_state(a, &blob));
    v2_blob_reader_init(&r, blob.data, blob.size);
    CHECK(v2_machine_load_state(b, &r));
    CHECK(v2_machine_state_hash(a) == v2_machine_state_hash(b));
    CHECK(b->gvram[12345] == 0xBEEF && b->tvram[0x60000] == 0x5A && b->sprite[0x400] == 0x11);
    CHECK(b->palette[3] == 0x77 && b->crtc[20] == 0x0111 && b->mfp.timer[3].counter == 42);
    CHECK(b->mfp.ier == 0x1234 && b->opm.reg[0x20] == 0xC7 && b->adpcm.decoder.signal == -300);
    CHECK(b->adpcm.decoder.step == 17 && b->raster.frame == 4321 && b->raster.line == 200);
    CHECK(b->devices_time == 123456700u && b->cpu.pc == 0x080ED2u && b->cpu.sr == 0x2700);
    /* Not over a machine of another memory size; not cut short. */
    v2_blob_reader_init(&r, blob.data, blob.size);
    CHECK(!v2_machine_load_state(small, &r));
    v2_blob_reader_init(&r, blob.data, blob.size - 1);
    CHECK(!v2_machine_load_state(b, &r));
    v2_blob_free(&blob);
    v2_machine_destroy(a);
    v2_machine_destroy(b);
    v2_machine_destroy(small);
    free(a);
    free(b);
    free(small);
}

void test_machine(void)
{
    const v2_log_level level = v2_log_get_level();
    v2_machine *m = calloc(1, sizeof *m);

    v2_log_set_level(V2_LOG_OFF);
    test_mfp_timers();
    test_mfp_gpip();
    CHECK(m != NULL && v2_machine_create(m, 1024 * 1024));
    if (m != NULL && m->ram != NULL) {
        test_memory_map(m);
        test_timing(m);
        test_state_hash(m);
        v2_machine_destroy(m);
    }
    free(m);
    test_machine_state();
    test_floppy_drives();
    test_floppy_timing();
    test_floppy_saves();
    v2_log_set_level(level);
}
