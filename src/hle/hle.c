/*
 * System software entry points, exception handling and boot.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/log.h"
#include "hle/hle_internal.h"
#include "hle/hle_watch.h"
#include "x68k/x68k_names.h"

#define LOG_TAG "hle"

/* Where the boot program and the overlays are entered. */
enum {
    GLANG_HEADER = V2_WATCH_GLANG_HEADER, /* VBOOT calls the .Z header of GLANG */
    OVERLAY_TEXT = V2_WATCH_OVERLAY_TEXT, /* VAL1 calls the overlays at the start of their text */
    Z_HEADER = 0x1C
};

/*
 * The start of VAL1. sub_080152 keeps the first character of the command line
 * in $09813A; sub_0801A2 then opens the developer menu when SHIFT (_BITSNS
 * group $E bit 0) and W (group 2 bit 2) are held and no character was given;
 * sub_08016C turns the character into the stage number ($0975E2).
 */
enum {
    VAL1_KEY_TESTS = V2_WATCH_VAL1_KEY_TESTS, /* sub_0801A2, entered once the command line is read */
    VAL1_KEYS_READ = V2_WATCH_VAL1_KEYS_READ, /* in sub_0801A2, after both key tests */
    VAL1_START_CHAR = 0x09813A, /* first character of the command line */
    KEY_SHIFT = 0x70,
    KEY_W = 0x12
};

/*
 * The start of GLANG. sub_040240 reads the inputs once (sub_0491F4: RETURN or
 * joystick trigger B set $04E5C6) and skips the opening when trigger B is
 * held; otherwise F5 (_BITSNS group $C bit 7) also skips it and leaves $FFFF
 * in $0FFFE0, which makes VAL1 load the music mode instead of the game.
 */
enum {
    GLANG_KEY_TESTS = V2_WATCH_GLANG_KEY_TESTS, /* sub_040240 */
    GLANG_KEYS_READ = V2_WATCH_GLANG_KEYS_READ, /* its RTS */
    KEY_RETURN = 0x1D,
    KEY_F5 = 0x67
};

/* ---------------------------------------------------------------------------------------------
 * Memory helpers
 */

uint8_t hle_read8(v2_hle *h, uint32_t address)
{
    return v2_bus_read8(h->m, address);
}

uint16_t hle_read16(v2_hle *h, uint32_t address)
{
    return v2_bus_read16(h->m, address);
}

uint32_t hle_read32(v2_hle *h, uint32_t address)
{
    return v2_bus_read32(h->m, address);
}

void hle_write8(v2_hle *h, uint32_t address, uint8_t value)
{
    v2_bus_write8(h->m, address, value);
}

void hle_write16(v2_hle *h, uint32_t address, uint16_t value)
{
    v2_bus_write16(h->m, address, value);
}

void hle_write32(v2_hle *h, uint32_t address, uint32_t value)
{
    v2_bus_write32(h->m, address, value);
}

size_t hle_read_string(v2_hle *h, uint32_t address, char *out, size_t capacity)
{
    size_t length = 0;

    if (capacity == 0) {
        return 0;
    }
    while (length + 1 < capacity) {
        const uint8_t c = hle_read8(h, address + (uint32_t)length);

        if (c == 0) {
            break;
        }
        out[length++] = (char)c;
    }
    out[length] = '\0';
    return length;
}

void hle_copy_out(v2_hle *h, uint32_t address, uint8_t *out, size_t size)
{
    uint8_t *ram = v2_machine_ram(h->m, address, (uint32_t)size);

    if (ram != NULL) {
        memcpy(out, ram, size);
        return;
    }
    for (size_t i = 0; i < size; ++i) {
        out[i] = hle_read8(h, address + (uint32_t)i);
    }
}

void hle_copy_in(v2_hle *h, uint32_t address, const uint8_t *data, size_t size)
{
    uint8_t *ram = v2_machine_ram(h->m, address, (uint32_t)size);

    if (ram != NULL) {
        memcpy(ram, data, size);
        return;
    }
    for (size_t i = 0; i < size; ++i) {
        hle_write8(h, address + (uint32_t)i, data[i]);
    }
}

void hle_printable(const char *text, char *out, size_t capacity)
{
    size_t length = 0;

    for (const unsigned char *p = (const unsigned char *)text; *p != '\0'; ++p) {
        if (length + 5 >= capacity) {
            break;
        }
        if (*p >= 0x20 && *p < 0x7F && *p != '\\' && *p != '"') {
            out[length++] = (char)*p;
        } else if (*p == '\r') {
            continue;
        } else {
            length += (size_t)snprintf(out + length, capacity - length, "\\x%02X", *p);
        }
    }
    out[length] = '\0';
}

/* ---------------------------------------------------------------------------------------------
 * Diagnostics
 */

const char *hle_module_at(const v2_hle *h, uint32_t address)
{
    address &= V2_M68K_ADDRESS_MASK;
    for (size_t i = h->trace.count; i-- > 0;) {
        const v2_trace_module *mod = &h->trace.module[i];

        if (mod->active && address >= mod->start && address < mod->start + mod->size) {
            return mod->name;
        }
    }
    if (address >= V2_ROM_BASE) {
        return "ROM";
    }
    return "?";
}

void hle_log_cpu(v2_hle *h, int level)
{
    const v2_m68k_cpu *cpu = &h->m->cpu;
    char line[256];
    size_t length;

    v2_log_write((v2_log_level)level, LOG_TAG,
                 "CPU: PC $%06X (%s) SR $%04X (%s, IPL %u) USP $%08X SSP $%08X, %llu instructions "
                 "interpreted, %llu native, last at $%06X",
                 cpu->pc, hle_module_at(h, cpu->pc), cpu->sr,
                 (cpu->sr & V2_SR_S) ? "supervisor" : "user", (cpu->sr >> 8) & 7u,
                 v2_m68k_get_usp(cpu), v2_m68k_get_ssp(cpu), (unsigned long long)cpu->instructions,
                 (unsigned long long)cpu->native_instructions, cpu->last_pc);
    v2_log_write((v2_log_level)level, LOG_TAG, "D0-D7: %08X %08X %08X %08X %08X %08X %08X %08X",
                 cpu->d[0], cpu->d[1], cpu->d[2], cpu->d[3], cpu->d[4], cpu->d[5], cpu->d[6],
                 cpu->d[7]);
    v2_log_write((v2_log_level)level, LOG_TAG, "A0-A7: %08X %08X %08X %08X %08X %08X %08X %08X",
                 cpu->a[0], cpu->a[1], cpu->a[2], cpu->a[3], cpu->a[4], cpu->a[5], cpu->a[6],
                 cpu->a[7]);
    length = (size_t)snprintf(line, sizeof line, "last instructions interpreted:");
    for (unsigned i = 0; i < 16; ++i) {
        const uint64_t index = cpu->instructions >= 16 ? cpu->instructions - 16 + i : i;

        if (index >= cpu->instructions) {
            break;
        }
        length += (size_t)snprintf(line + length, sizeof line - length, " %06X",
                                   cpu->history[index % V2_M68K_HISTORY]);
        if (length >= sizeof line) {
            break;
        }
    }
    v2_log_write((v2_log_level)level, LOG_TAG, "%s", line);
    length = (size_t)snprintf(line, sizeof line, "stack at $%06X:", cpu->a[7]);
    for (unsigned i = 0; i < 8; ++i) {
        const uint8_t *p = v2_machine_ram(h->m, cpu->a[7] + 4u * i, 4);

        if (p == NULL) {
            break; /* outside RAM: not read, to avoid device side effects */
        }
        length += (size_t)snprintf(line + length, sizeof line - length, " %02X%02X%02X%02X", p[0],
                                   p[1], p[2], p[3]);
        if (length >= sizeof line) {
            break;
        }
    }
    v2_log_write((v2_log_level)level, LOG_TAG, "%s", line);
}

void hle_fatal(v2_hle *h, const char *format, ...)
{
    va_list args;

    va_start(args, format);
    vsnprintf(h->stop_reason, sizeof h->stop_reason, format, args);
    va_end(args);
    V2_LOGE(LOG_TAG, "machine stopped: %s", h->stop_reason);
    hle_log_cpu(h, V2_LOG_ERROR);
    h->stopped = true;
    h->m->cpu.halted = true;
}

/* ---------------------------------------------------------------------------------------------
 * Programs
 */

void hle_program_loaded(v2_hle *h, const char *name, uint32_t text, uint32_t size,
                        uint32_t listing_base, uint32_t file_crc)
{
    V2_LOGI(LOG_TAG, "%s starts at frame %llu (%.1f s of machine time)", name,
            (unsigned long long)h->m->raster.frame,
            (double)h->m->cpu.cycles / (double)V2_CPU_CLOCK_HZ);
    if (h->trace_ready) {
        v2_trace_activate(&h->trace, name, text, size, listing_base);
    }
    if (h->program_observer != NULL) {
        h->program_observer(h->program_context, name, text, size, file_crc);
    }
}

void v2_hle_set_program_observer(v2_hle *h, v2_hle_program_observer observer, void *context)
{
    h->program_observer = observer;
    h->program_context = context;
}

void v2_hle_set_return_site(v2_hle *h, v2_hle_return_site site, void *context)
{
    h->return_site = site;
    h->return_site_context = context;
}

uint32_t hle_return_site(const v2_hle *h, uint32_t address)
{
    return h->return_site != NULL ? h->return_site(h->return_site_context, address) : address;
}

/* A .Z program is entered at header_address (its header) or at its text. */
static void identify_program(v2_hle *h, uint32_t header_address)
{
    v2_machine *m = h->m;
    const v2_trace_known *k;
    const char *active = hle_module_at(h, header_address + Z_HEADER);
    size_t differences = 0;

    if (!h->trace_ready) {
        return;
    }
    k = v2_trace_identify(&h->trace, m->ram, m->ram_size, header_address, &differences);
    if (k != NULL) {
        if (strcmp(active, k->name) == 0) {
            return;
        }
        if (differences == 0) {
            V2_LOGI(LOG_TAG,
                    "%s unpacked by the game at $%06X: %zu bytes, identical to the program on the "
                    "disk",
                    k->name, header_address + Z_HEADER, k->size);
        } else {
            V2_LOGI(LOG_TAG,
                    "%s unpacked by the game at $%06X: %zu bytes, same code as the program on the "
                    "disk, %zu data bytes differ",
                    k->name, header_address + Z_HEADER, k->size, differences);
        }
        hle_program_loaded(h, k->name, k->load_address, k->text_size + k->data_size,
                           k->listing_base, k->crc);
        return;
    }
    {
        const uint8_t *header = v2_machine_ram(m, header_address, Z_HEADER);
        uint32_t size = 0x1000;

        if (header != NULL && header[0] == 0x60 && header[1] == 0x1A) {
            size = (uint32_t)(header[2] << 24 | header[3] << 16 | header[4] << 8 | header[5]) +
                   (uint32_t)(header[6] << 24 | header[7] << 16 | header[8] << 8 | header[9]);
            if (size > 0x100000) {
                size = 0x1000;
            }
        }
        V2_LOGW(LOG_TAG, "program entered at $%06X matches none of the game's programs (header %s)",
                header_address + Z_HEADER,
                header != NULL && header[0] == 0x60 && header[1] == 0x1A ? "$601A" : "absent");
        hle_program_loaded(h, "UNKNOWN", header_address + Z_HEADER, size,
                           header_address + Z_HEADER, 0);
    }
}

/* True when memory holds VAL1's start code (original and translated versions alike). */
static bool val1_start_code(v2_hle *h)
{
    /* sub_080152: cmpa.l #0,a2; beq.s; move.w (a2),d0; and.w #$FF,d0; move.w d0,($09813A).l */
    static const uint8_t read_char[20] = {0xB5, 0xFC, 0x00, 0x00, 0x00, 0x00, 0x67,
                                          0x0C, 0x30, 0x12, 0xC0, 0x7C, 0x00, 0xFF,
                                          0x33, 0xC0, 0x00, 0x09, 0x81, 0x3A};
    /* sub_0801A2: bsr.w sub_0818D0; tst.w d0; beq.s; bsr.w sub_0803C6; tst.w d0; beq.s */
    static const uint8_t key_tests[16] = {0x61, 0x00, 0x17, 0x2C, 0x4A, 0x40, 0x67, 0x32,
                                          0x61, 0x00, 0x02, 0x1A, 0x4A, 0x40, 0x67, 0x2A};
    /* sub_08016C: tst.w ($0975E2).l; bne.s; move.w #1,($0975E2).l; move.w ($09813A).l,d0 */
    static const uint8_t to_stage[22] = {0x4A, 0x79, 0x00, 0x09, 0x75, 0xE2, 0x66, 0x2C,
                                         0x33, 0xFC, 0x00, 0x01, 0x00, 0x09, 0x75, 0xE2,
                                         0x30, 0x39, 0x00, 0x09, 0x81, 0x3A};
    const uint8_t *a = v2_machine_ram(h->m, 0x080152, sizeof read_char);
    const uint8_t *b = v2_machine_ram(h->m, VAL1_KEY_TESTS, sizeof key_tests);
    const uint8_t *c = v2_machine_ram(h->m, 0x08016C, sizeof to_stage);

    return a != NULL && b != NULL && c != NULL && memcmp(a, read_char, sizeof read_char) == 0 &&
           memcmp(b, key_tests, sizeof key_tests) == 0 && memcmp(c, to_stage, sizeof to_stage) == 0;
}

static void force_key(v2_hle *h, unsigned code)
{
    h->forced_keys[code >> 3] |= (uint8_t)(1u << (code & 7u));
}

/*
 * True when memory holds GLANG's start code (sub_040240). The translated
 * version replaces the setting of the F5 test (move.w #$C,d1; moveq #4,d0) by
 * a call to its own code, which tests F6 then sets the same registers.
 */
static bool glang_start_code(v2_hle *h)
{
    /* move.w #0,($04A2D4).l; bsr.w sub_042E2E; jsr (sub_0491F4).l; bsr.w sub_042E44;
       tst.w ($04E5C6).l; bne.s */
    static const uint8_t inputs[30] = {0x33, 0xFC, 0x00, 0x00, 0x00, 0x04, 0xA2, 0xD4,
                                       0x61, 0x00, 0x2B, 0xE4, 0x4E, 0xB9, 0x00, 0x04,
                                       0x91, 0xF4, 0x61, 0x00, 0x2B, 0xF0, 0x4A, 0x79,
                                       0x00, 0x04, 0xE5, 0xC6, 0x66, 0x20};
    /* move.w #$C,d1; moveq #4,d0, or jsr (address).l */
    static const uint8_t setting[6] = {0x32, 0x3C, 0x00, 0x0C, 0x70, 0x04};
    /* trap #15; btst #7,d0 */
    static const uint8_t f5_test[6] = {0x4E, 0x4F, 0x08, 0x00, 0x00, 0x07};
    const uint8_t *p = v2_machine_ram(h->m, GLANG_KEY_TESTS, 42);

    return p != NULL && memcmp(p, inputs, sizeof inputs) == 0 &&
           (memcmp(p + 30, setting, sizeof setting) == 0 || (p[30] == 0x4E && p[31] == 0xB9)) &&
           memcmp(p + 36, f5_test, sizeof f5_test) == 0;
}

/* GLANG is about to read the inputs that decide on the opening. */
static void glang_start(v2_hle *h)
{
    const v2_hle_start *s = &h->start;

    if (h->glang_seen || (!s->skip_opening && !s->music_mode)) {
        return;
    }
    h->glang_seen = true;
    if (!glang_start_code(h)) {
        V2_LOGW(LOG_TAG, "the program at $040000 does not have GLANG's start code: opening "
                         "options ignored");
        return;
    }
    if (s->music_mode) {
        force_key(h, KEY_F5);
        V2_LOGI(LOG_TAG, "GLANG skips the opening for the music mode (F5 held as it starts)");
    } else {
        force_key(h, KEY_RETURN);
        V2_LOGI(LOG_TAG, "GLANG skips the opening (RETURN held as it starts)");
    }
}

/* VAL1 has read its command line and is about to test SHIFT and W: applies the start options. */
static void val1_start(v2_hle *h)
{
    const v2_hle_start *s = &h->start;

    if (h->start_seen || (s->stage == 0 && !s->developer_menu)) {
        return;
    }
    h->start_seen = true;
    if (!val1_start_code(h)) {
        V2_LOGW(LOG_TAG, "the program at $080000 does not have VAL1's start code: start options "
                         "ignored");
        return;
    }
    if (s->stage != 0) {
        const unsigned c = s->stage < 10 ? '0' + s->stage : 'A' + (s->stage - 10);

        hle_write16(h, VAL1_START_CHAR, (uint16_t)c);
        V2_LOGI(LOG_TAG, "VAL1 starts at stage %u (command-line argument \"%c\")", s->stage, c);
        return;
    }
    force_key(h, KEY_SHIFT);
    force_key(h, KEY_W);
    V2_LOGI(LOG_TAG, "VAL1 opens its developer menu (SHIFT and W held as it starts)");
}

static void on_watch(void *context, v2_m68k_cpu *cpu, uint32_t pc)
{
    v2_hle *h = context;

    (void)cpu;
    if (pc == GLANG_HEADER) {
        identify_program(h, GLANG_HEADER);
    } else if (pc == OVERLAY_TEXT) {
        identify_program(h, OVERLAY_TEXT - Z_HEADER);
    } else if (pc == VAL1_KEY_TESTS) {
        val1_start(h);
    } else if (pc == GLANG_KEY_TESTS) {
        glang_start(h);
    } else if (pc == VAL1_KEYS_READ || pc == GLANG_KEYS_READ) {
        memset(h->forced_keys, 0, sizeof h->forced_keys);
    }
}

uint8_t hle_key_group(const v2_hle *h, unsigned n)
{
    return (uint8_t)(h->keys[n & 15u] | h->forced_keys[n & 15u]);
}

unsigned hle_wanted_disk(v2_hle *h, unsigned drive, uint32_t caller_pc)
{
    /*
     * VAL1 checks the disk in a drive by reading its DISKNO.TXT: the routine at
     * $091188 compares it with the word at $091184 (disk wanted) for the drive
     * in $091186, and ejects through $091206 when it differs. The routine is
     * recognised by its code (moveq #$4F,d0; move.w #$90,d1; add.w ($091186).l,d1;
     * lsl.w #8,d1; trap #15), which the translated version keeps.
     */
    static const uint8_t eject_call[16] = {0x70, 0x4F, 0x32, 0x3C, 0x00, 0x90, 0xD2, 0x79,
                                           0x00, 0x09, 0x11, 0x86, 0xE1, 0x49, 0x4E, 0x4F};
    const uint8_t *code = v2_machine_ram(h->m, 0x091206, sizeof eject_call);

    if (code != NULL && memcmp(code, eject_call, sizeof eject_call) == 0 &&
        caller_pc >= 0x091206 && caller_pc < 0x091232 && hle_read16(h, 0x091186) == drive) {
        const unsigned wanted = hle_read16(h, 0x091184);

        if (wanted >= 1 && wanted <= 9) {
            return wanted;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------------
 * Mode switches
 */

void hle_super(v2_hle *h, uint32_t stack, uint32_t return_pc)
{
    hle_super_on(h, &h->m->cpu, stack, return_pc, true);
}

void hle_super_on(v2_hle *h, v2_m68k_cpu *cpu, uint32_t stack, uint32_t return_pc, bool count)
{
    const uint32_t frame = cpu->a[7];
    const uint16_t caller_sr = hle_read16(h, frame);
    const bool caller_super = (caller_sr & V2_SR_S) != 0;
    const uint32_t caller_ssp = frame + 6;

    if (stack == 0) {
        if (caller_super) {
            /* Already in supervisor mode: nothing changes. */
            h->b_super_nested += count ? 1u : 0u;
            cpu->d[0] = 0xFFFFFFFFu;
            cpu->a[7] = caller_ssp;
            cpu->sr = caller_sr;
            cpu->pc = return_pc;
            return;
        }
        /* Supervisor mode on the caller's stack; the system stack pointer is returned. */
        cpu->d[0] = caller_ssp;
        cpu->a[7] = cpu->usp;
        cpu->sr = (uint16_t)(caller_sr | V2_SR_S);
        cpu->pc = return_pc;
        return;
    }
    if (!caller_super || stack == 0xFFFFFFFFu) {
        /* Already in user mode, or the value of a nested call: nothing changes. */
        if (stack == 0xFFFFFFFFu && count) {
            ++h->b_super_nested;
        }
        cpu->d[0] = 0;
        cpu->a[7] = caller_ssp;
        v2_m68k_set_sr(cpu, caller_sr);
        cpu->pc = return_pc;
        return;
    }
    /* Back to user mode: the caller's stack becomes the user stack. */
    cpu->usp = caller_ssp;
    cpu->a[7] = stack;
    v2_m68k_set_sr(cpu, (uint16_t)(caller_sr & ~V2_SR_S));
    cpu->d[0] = 0;
    cpu->pc = return_pc;
}

/* ---------------------------------------------------------------------------------------------
 * Calls waiting for the drives
 */

enum {
    WAIT_RETRY_CYCLES = 100,
    WAIT_STALE_CYCLES = 10000000 /* a wait not resumed for 1 s past its end is forgotten */
};

static bool is_retry(const v2_hle *h, unsigned call)
{
    return h->wait.active && h->wait.call == call && h->wait.frame == h->m->cpu.a[7];
}

hle_timing hle_call_timing(v2_hle *h, unsigned call)
{
    const uint64_t now = h->m->cpu.cycles;

    if (h->wait.active && now > h->wait.until + WAIT_STALE_CYCLES) {
        h->wait.active = false;
    }
    if (!h->wait.active) {
        return HLE_TIMING_NEW;
    }
    if (!is_retry(h, call)) {
        return HLE_TIMING_DONE; /* a call nested in the wait (from an interrupt): not timed */
    }
    if (now < h->wait.until) {
        return HLE_TIMING_WAIT;
    }
    h->wait.active = false;
    return HLE_TIMING_DONE;
}

bool hle_call_delay(v2_hle *h, unsigned call, uint64_t until)
{
    if (until <= h->m->cpu.cycles) {
        return true;
    }
    h->wait.active = true;
    h->wait.call = call;
    h->wait.frame = h->m->cpu.a[7];
    h->wait.until = until;
    return false;
}

/*
 * A call that returned without completing runs again later. While it waits for
 * the drives the CPU idles up to the end of the wait, or of the current run
 * slice so that interrupts are taken on time.
 */
static void idle_before_retry(v2_hle *h)
{
    v2_m68k_cpu *cpu = &h->m->cpu;
    uint64_t target = cpu->cycles + WAIT_RETRY_CYCLES;

    if (h->wait.active && h->wait.until > cpu->cycles) {
        target = h->wait.until < cpu->run_end ? h->wait.until : cpu->run_end;
        if (target < cpu->cycles + 4) {
            target = cpu->cycles + 4;
        }
        h->wait_cycles += target - cpu->cycles;
    }
    cpu->cycles = target;
}

/* ---------------------------------------------------------------------------------------------
 * Entry points
 */

static void dispatch_trap15(v2_hle *h)
{
    v2_m68k_cpu *cpu = &h->m->cpu;
    const unsigned number = cpu->d[0] & 0xFFu;
    const uint32_t routine = hle_read32(h, HLE_IOCS_TABLE + 4u * number);

    /* Accesses made on behalf of the program are logged at its TRAP #15. */
    cpu->last_pc = hle_return_site(h, hle_read32(h, cpu->a[7] + 2)) - 2;
    if (!is_retry(h, HLE_CALL_IOCS + number)) {
        ++h->iocs_count[number];
    }
    if (routine == HLE_IOCS_ENTRY(number)) {
        if (number == 0x81) {
            hle_super(h, cpu->a[1], hle_read32(h, cpu->a[7] + 2));
            cpu->cycles += 40;
            return;
        }
        if (!iocs_call(h, number)) {
            idle_before_retry(h); /* waiting: the call runs again */
            return;
        }
        if (!cpu->halted) {
            v2_m68k_return_from_exception(cpu);
        }
        cpu->cycles += 40;
        return;
    }
    /* A routine installed by a program: called like the IPL does, ended by IOCS_RETURN. */
    if (!h->iocs_logged[number]) {
        h->iocs_logged[number] = 1;
        V2_LOGI(LOG_TAG, "IOCS $%02X %s goes to the program's routine at $%06X (%s)", number,
                v2_iocs_name(number) != NULL ? v2_iocs_name(number) : "", routine,
                hle_module_at(h, routine));
    }
    v2_m68k_push32(cpu, HLE_IOCS_RETURN);
    cpu->pc = routine;
}

static void dispatch_line_f(v2_hle *h)
{
    v2_m68k_cpu *cpu = &h->m->cpu;
    const uint32_t frame = cpu->a[7];
    const uint16_t sr = hle_read16(h, frame);
    const uint32_t pc = hle_read32(h, frame + 2);
    /*
     * The instruction of the call: at the stacked PC, unless the call comes
     * from the game's code rewritten in C, whose return address stands for
     * the game's own instruction (see v2_hle_set_return_site).
     */
    const uint32_t at = (hle_return_site(h, pc + 2) - 2) & V2_M68K_ADDRESS_MASK;
    const uint16_t opcode = hle_read16(h, at);
    const uint32_t args = (sr & V2_SR_S) ? frame + 6 : cpu->usp;
    uint32_t result = 0;

    if ((opcode & 0xFF00u) != 0xFF00u) {
        hle_fatal(h, "line-F instruction $%04X at $%06X (%s) is not a DOS call", opcode, at,
                  hle_module_at(h, at));
        return;
    }
    if (!is_retry(h, HLE_CALL_DOS + (opcode & 0xFFu))) {
        ++h->dos_count[opcode & 0xFFu];
    }
    h->dos_caller = at;
    cpu->last_pc = at;
    if (dos_call(h, opcode & 0xFFu, args, &result)) {
        cpu->d[0] = result;
        hle_write32(h, frame + 2, pc + 2);
        v2_m68k_return_from_exception(cpu);
        cpu->cycles += WAIT_RETRY_CYCLES;
        return;
    }
    if (cpu->pc == HLE_VECTOR_ENTRY(V2_VEC_LINE_F)) {
        idle_before_retry(h); /* waiting: the call runs again */
    } else {
        cpu->cycles += WAIT_RETRY_CYCLES;
    }
}

static bool is_interrupt_vector(unsigned vector)
{
    return (vector >= V2_VEC_SPURIOUS && vector <= 31) || vector >= 64;
}

static void default_exception(v2_hle *h, unsigned vector)
{
    v2_m68k_cpu *cpu = &h->m->cpu;
    const char *name = v2_vector_name(vector);
    const uint32_t frame = cpu->a[7];

    ++h->vector_count[vector];
    if (vector >= 0x64 && vector <= 0x6B) {
        /*
         * DMAC interrupt left to the system: acknowledged as the IPL does (CSR
         * cleared); at the end of an ADPCM transfer (the IOCS ADPCM calls end
         * that way), the voice also stops, outputs off.
         */
        if (vector >= 0x6A) {
            v2_bus_write8(h->m, 0xE9A007, 0x01);
            v2_bus_write8(h->m, 0xE9A007, 0x03);
            v2_bus_write8(h->m, 0xE92001, 0x01);
        }
        v2_bus_write8(h->m, 0xE84000u + 0x40u * ((vector - 0x64u) / 2u), 0xFF);
        if (!h->vector_logged[vector]) {
            h->vector_logged[vector] = 1;
            V2_LOGD(LOG_TAG, "DMAC interrupt $%02X served by the system (from $%06X, %s)", vector,
                    hle_read32(h, frame + 2), hle_module_at(h, hle_read32(h, frame + 2)));
        }
        v2_m68k_return_from_exception(cpu);
        return;
    }
    if (vector == V2_VEC_TRACE || is_interrupt_vector(vector) ||
        (vector >= V2_VEC_TRAP && vector < V2_VEC_TRAP + 15)) {
        if (!h->vector_logged[vector]) {
            /*
             * The MFP interrupts all have a system handler on the machine (the
             * IOCS timer and keyboard services), which ends them: one left to
             * the system is normal (the game removes its timer D routine before
             * loading the ending, whose own driver installs another).
             */
            const bool mfp = vector >= 0x40 && vector < 0x50;

            h->vector_logged[vector] = 1;
            v2_log_write(mfp ? V2_LOG_INFO : V2_LOG_WARN, LOG_TAG,
                         "exception vector $%02X%s%s%s has no handler%s (from $%06X, %s)", vector,
                         name != NULL ? " (" : "", name != NULL ? name : "",
                         name != NULL ? ")" : "", mfp ? ": served by the system" : ": ignored",
                         hle_read32(h, frame + 2), hle_module_at(h, hle_read32(h, frame + 2)));
        }
        v2_m68k_return_from_exception(cpu);
        return;
    }
    if (vector == V2_VEC_BUS_ERROR || vector == V2_VEC_ADDRESS_ERROR) {
        const uint32_t address = hle_read32(h, frame + 2);
        const uint32_t pc = hle_read32(h, frame + 10);

        hle_fatal(h, "%s: access to $%06X, instruction near $%06X (%s)",
                  vector == V2_VEC_BUS_ERROR ? "bus error" : "address error", address, pc,
                  hle_module_at(h, pc));
        return;
    }
    {
        const uint32_t pc = hle_read32(h, frame + 2);

        hle_fatal(h, "exception vector $%02X%s%s%s at $%06X (%s), opcode $%04X", vector,
                  name != NULL ? " (" : "", name != NULL ? name : "", name != NULL ? ")" : "", pc,
                  hle_module_at(h, pc), hle_read16(h, pc));
    }
}

static bool hle_hook(void *context, v2_m68k_cpu *cpu, uint32_t pc)
{
    v2_hle *h = context;
    const uint32_t offset = pc - V2_ROM_BASE;

    if (offset < 0x200) {
        /* IOCS routine called directly (through the IOCS table): ends with RTS. */
        const unsigned number = offset / 2;

        if (!is_retry(h, HLE_CALL_IOCS + number)) {
            ++h->iocs_count[number];
        }
        if (iocs_call(h, number)) {
            if (!cpu->halted) {
                cpu->pc = v2_m68k_pop32(cpu);
            }
        } else {
            idle_before_retry(h);
        }
        return true;
    }
    if (offset < 0x400) {
        const unsigned vector = (offset - 0x200) / 2;

        if (vector == V2_VEC_TRAP + 15) {
            dispatch_trap15(h);
        } else if (vector == V2_VEC_LINE_F) {
            dispatch_line_f(h);
        } else {
            default_exception(h, vector);
        }
        return true;
    }
    if (pc == HLE_IOCS_RETURN) {
        v2_m68k_return_from_exception(cpu);
        return true;
    }
    if (pc == HLE_PROCESS_EXIT) {
        dos_exit_process(h, 0);
        return true;
    }
    hle_fatal(h, "execution reached the IPL ROM area at $%06X", pc);
    return true;
}

void v2_hle_shadow_begin(v2_hle *h)
{
    h->shadow_console = h->console;
}

bool v2_hle_shadow_call(v2_hle *h, v2_m68k_cpu *cpu, uint32_t pc, uint32_t *service,
                        uint16_t *inputs)
{
    const uint32_t offset = (pc & V2_M68K_ADDRESS_MASK) - V2_ROM_BASE;

    *service = 0;
    *inputs = 0;
    if (offset < 0x200) {
        /* IOCS routine called through the table: ends with RTS. */
        const unsigned number = offset / 2;

        if (!iocs_shadow_call(h, cpu, number, inputs)) {
            return false;
        }
        cpu->pc = v2_m68k_pop32(cpu);
        cpu->cycles += 40;
        *service = 0x100u + number;
        return true;
    }
    if (offset == HLE_VECTOR_ENTRY(V2_VEC_TRAP + 15) - V2_ROM_BASE) {
        const unsigned number = cpu->d[0] & 0xFFu;
        const uint32_t routine = hle_read32(h, HLE_IOCS_TABLE + 4u * number);
        const uint32_t return_pc = hle_read32(h, cpu->a[7] + 2u);

        if (routine != HLE_IOCS_ENTRY(number)) {
            /* A routine installed by the program, called as dispatch_trap15 calls it. */
            v2_m68k_push32(cpu, HLE_IOCS_RETURN);
            cpu->pc = routine;
            *service = 0x200u + number;
            return true;
        }
        if (number == 0x81) {
            hle_super_on(h, cpu, cpu->a[1], return_pc, false);
            *inputs = 1u << 9; /* A1 */
        } else if (iocs_shadow_call(h, cpu, number, inputs)) {
            v2_m68k_return_from_exception(cpu);
        } else {
            return false;
        }
        cpu->cycles += 40;
        *service = 0x100u + number;
        return true;
    }
    if ((pc & V2_M68K_ADDRESS_MASK) == HLE_IOCS_RETURN) {
        v2_m68k_return_from_exception(cpu);
        return true;
    }
    return false;
}

/* ---------------------------------------------------------------------------------------------
 * Life cycle
 */

v2_hle *v2_hle_create(v2_machine *machine, v2_disk_set *disks, const char *save_dir)
{
    v2_hle *h = calloc(1, sizeof *h);

    if (h == NULL) {
        return NULL;
    }
    h->m = machine;
    h->disks = disks;
    v2_fdd_init(&h->fdd, disks, save_dir);
    h->trace_ready = v2_trace_init(&h->trace, &machine->cpu, disks);
    if (!h->trace_ready) {
        V2_LOGW(LOG_TAG, "not enough memory for the execution trace");
    }
    return h;
}

void v2_hle_destroy(v2_hle *h)
{
    if (h == NULL) {
        return;
    }
    dos_shutdown(h);
    if (h->trace_ready) {
        v2_trace_free(&h->trace);
    }
    free(h);
}

/* Name of the program the boot disk starts, from TITLE.SYS (offset 8), or VBOOT.X. */
static void boot_program_name(v2_hle *h, char *out, size_t capacity)
{
    const v2_fat_volume *volume = v2_fdd_volume(&h->fdd, 0);
    uint8_t *data = NULL;
    size_t size = 0;

    snprintf(out, capacity, "VBOOT.X");
    if (volume != NULL && v2_fat_read_path(volume, "TITLE.SYS", &data, &size, NULL)) {
        if (size >= 0x18) {
            char name[17];
            size_t length = 0;

            while (length < 16 && data[8 + length] > 0x20 && data[8 + length] < 0x7F) {
                name[length] = (char)data[8 + length];
                ++length;
            }
            name[length] = '\0';
            if (length > 0) {
                snprintf(out, capacity, "%s", name);
            }
        }
        free(data);
        V2_LOGI(LOG_TAG, "TITLE.SYS names %s as the program to start", out);
    } else {
        V2_LOGW(LOG_TAG, "no TITLE.SYS on the boot disk: starting %s", out);
    }
}

bool v2_hle_boot(v2_hle *h)
{
    v2_machine *m = h->m;
    v2_m68k_cpu *cpu = &m->cpu;
    char program[32];

    v2_machine_reset(m);

    /* IPL ROM area: every entry point holds an RTE, in case a program reads them. */
    for (uint32_t offset = 0; offset < HLE_HOOK_END - V2_ROM_BASE; offset += 2) {
        m->rom[offset] = 0x4E;
        m->rom[offset + 1] = 0x73;
    }
    /* Exception vectors and IOCS call table. */
    hle_write32(h, 0, HLE_SYSTEM_STACK);
    hle_write32(h, 4, HLE_VECTOR_ENTRY(1));
    for (unsigned vector = 2; vector < 256; ++vector) {
        hle_write32(h, vector * 4u, HLE_VECTOR_ENTRY(vector));
    }
    for (unsigned number = 0; number < 256; ++number) {
        hle_write32(h, HLE_IOCS_TABLE + number * 4u, HLE_IOCS_ENTRY(number));
    }
    /* MFP: vectors $40-$4F, automatic end of interrupt. */
    v2_bus_write8(m, 0xE88001u + 2u * V2_MFP_VR, 0x40);
    /*
     * DMAC: normal and error interrupt vectors $64-$6B for channels 0-3, as the
     * IPL sets them; the game installs its ADPCM handlers on $6A/$6B and leaves
     * these registers alone.
     */
    for (unsigned ch = 0; ch < 4; ++ch) {
        v2_bus_write8(m, 0xE84025u + 0x40u * ch, (uint8_t)(0x64u + 2u * ch));
        v2_bus_write8(m, 0xE84027u + 0x40u * ch, (uint8_t)(0x65u + 2u * ch));
    }
    /*
     * Channel 3 set up for the ADPCM voice: the game's drivers only write its
     * operation, addresses and counts, and GLANG not even its device address.
     * Device control: cycle steal, 8-bit device; sequence: memory address
     * counting up, device address fixed; supervisor data function codes.
     */
    v2_bus_write8(m, 0xE840C4, 0x80);
    v2_bus_write8(m, 0xE840C6, 0x04);
    v2_bus_write32(m, 0xE840D4, 0xE92003);
    v2_bus_write8(m, 0xE840E9, 0x05);
    v2_bus_write8(m, 0xE840F1, 0x05);
    v2_bus_write8(m, 0xE840F9, 0x05);

    cpu->hook_start = V2_ROM_BASE;
    cpu->hook_end = HLE_HOOK_END;
    cpu->hook = hle_hook;
    cpu->hook_context = h;
    cpu->watch[0] = GLANG_HEADER;
    cpu->watch[1] = OVERLAY_TEXT;
    cpu->watch_count = 2;
    if (h->start.stage != 0 || h->start.developer_menu) {
        cpu->watch[cpu->watch_count++] = VAL1_KEY_TESTS;
        cpu->watch[cpu->watch_count++] = VAL1_KEYS_READ;
    }
    if (h->start.skip_opening || h->start.music_mode) {
        cpu->watch[cpu->watch_count++] = GLANG_KEY_TESTS;
        cpu->watch[cpu->watch_count++] = GLANG_KEYS_READ;
    }
    cpu->watcher = on_watch;
    cpu->watch_context = h;
    cpu->sr = V2_SR_S | V2_SR_IPL;
    cpu->a[7] = HLE_SYSTEM_STACK;
    cpu->halted = false;

    iocs_init(h);
    dos_init(h);
    V2_LOGI(LOG_TAG, "system ready: %u KiB of RAM, programs from $%06X, system stack at $%06X",
            m->ram_size / 1024u, (unsigned)HLE_USER_MEMORY, (unsigned)HLE_SYSTEM_STACK);
    boot_program_name(h, program, sizeof program);
    if (!dos_start_boot_program(h, program)) {
        snprintf(h->stop_reason, sizeof h->stop_reason, "cannot start %s", program);
        h->stopped = true;
        cpu->halted = true;
        return false;
    }
    return true;
}

void v2_hle_set_fast_disk(v2_hle *h, bool fast)
{
    h->fdd.instant = fast;
}

bool v2_hle_stage_startable(unsigned stage)
{
    return (stage >= 1 && stage <= 9) || (stage >= 13 && stage <= 16);
}

void v2_hle_set_start(v2_hle *h, const v2_hle_start *start)
{
    h->start = *start;
    if (h->start.stage != 0 && !v2_hle_stage_startable(h->start.stage)) {
        V2_LOGW(LOG_TAG, "stage %u cannot be started directly: normal start", h->start.stage);
        h->start.stage = 0;
    }
    if (h->start.stage != 0) {
        h->start.developer_menu = false;
    }
}

void v2_hle_set_key(v2_hle *h, unsigned scancode, bool pressed)
{
    if (scancode == 0 || scancode >= 128) {
        return;
    }
    if (pressed) {
        h->keys[scancode >> 3] |= (uint8_t)(1u << (scancode & 7u));
    } else {
        h->keys[scancode >> 3] &= (uint8_t)~(1u << (scancode & 7u));
    }
}

void v2_hle_set_joystick(v2_hle *h, unsigned port, uint8_t bits)
{
    if (port < 2) {
        h->m->joystick[port] = bits;
    }
}

void v2_hle_begin_frame(v2_hle *h)
{
    uint8_t *matrix = v2_machine_ram(h->m, HLE_KEY_MATRIX, sizeof h->keys);

    if (matrix != NULL) {
        for (unsigned n = 0; n < sizeof h->keys; ++n) {
            matrix[n] = hle_key_group(h, n);
        }
    }
}

bool v2_hle_stopped(const v2_hle *h)
{
    return h->stopped || h->m->cpu.halted;
}

const char *v2_hle_stop_reason(const v2_hle *h)
{
    return h->stop_reason;
}

void v2_hle_describe(const v2_hle *h, char *out, size_t capacity)
{
    const v2_m68k_cpu *cpu = &h->m->cpu;

    snprintf(out, capacity, "%s PC $%06X%s", hle_module_at(h, cpu->last_pc), cpu->last_pc,
             cpu->stopped ? " (STOP)" : "");
}

void v2_hle_log_state(v2_hle *h)
{
    hle_log_cpu(h, V2_LOG_INFO);
}

void v2_hle_shutdown(v2_hle *h, const char *trace_path)
{
    char line[512];
    size_t length = 0;

    for (unsigned n = 0; n < 256; ++n) {
        if (h->iocs_count[n] != 0 && length + 32 < sizeof line) {
            const char *name = v2_iocs_name(n);

            length +=
                (size_t)snprintf(line + length, sizeof line - length, " %s:%llu",
                                 name != NULL ? name : "?", (unsigned long long)h->iocs_count[n]);
        }
    }
    V2_LOGI(LOG_TAG, "IOCS calls:%s", length > 0 ? line : " none");
    length = 0;
    for (unsigned n = 0; n < 256; ++n) {
        if (h->dos_count[n] != 0 && length + 32 < sizeof line) {
            const char *name = v2_dos_name(n);

            length +=
                (size_t)snprintf(line + length, sizeof line - length, " %s:%llu",
                                 name != NULL ? name : "?", (unsigned long long)h->dos_count[n]);
        }
    }
    V2_LOGI(LOG_TAG, "DOS calls:%s", length > 0 ? line : " none");
    length = 0;
    for (unsigned n = 0; n < 256; ++n) {
        if (h->vector_count[n] != 0 && length + 32 < sizeof line) {
            length += (size_t)snprintf(line + length, sizeof line - length, " $%02X:%llu", n,
                                       (unsigned long long)h->vector_count[n]);
        }
    }
    if (length > 0) {
        V2_LOGI(LOG_TAG, "exceptions without a handler:%s", line);
    }
    if (h->b_super_nested > 0) {
        V2_LOGI(LOG_TAG, "_B_SUPER calls without effect (already in the requested mode): %u",
                h->b_super_nested);
    }
    {
        const v2_mfp *mfp = &h->m->mfp;

        length = 0;
        for (unsigned ch = 0; ch < 16; ++ch) {
            if (mfp->interrupts[ch] != 0 && length + 32 < sizeof line) {
                length += (size_t)snprintf(line + length, sizeof line - length,
                                           " vector $%02X:%llu", (mfp->vr & 0xF0u) | ch,
                                           (unsigned long long)mfp->interrupts[ch]);
            }
        }
        V2_LOGI(LOG_TAG, "MFP interrupts:%s", length > 0 ? line : " none");
    }
    iocs_flush_glyph_text(h);
    V2_LOGI(LOG_TAG, "floppy: %llu sectors read, %llu written, %u disk changes",
            (unsigned long long)h->fdd.sectors_read, (unsigned long long)h->fdd.sectors_written,
            h->fdd.ejects);
    if (h->fdd.instant) {
        V2_LOGI(LOG_TAG, "floppy access times: none (fast disk mode)");
    } else {
        V2_LOGI(LOG_TAG,
                "floppy access times: %llu commands taking %.1f s, %.1f s of program time "
                "waiting for them",
                (unsigned long long)h->fdd.commands, (double)h->fdd.busy_cycles / V2_CPU_CLOCK_HZ,
                (double)h->wait_cycles / V2_CPU_CLOCK_HZ);
    }
    v2_machine_log_io_summary(h->m);
    if (h->trace_ready && trace_path != NULL) {
        v2_trace_write(&h->trace, trace_path);
    }
}

/* ---------------------------------------------------------------------------------------------
 * State
 */

enum { STATE_VERSION = 1 };

static void save_console(const hle_console *c, v2_blob *b)
{
    v2_blob_u32(b, c->x);
    v2_blob_u32(b, c->y);
    v2_blob_u32(b, c->color);
    v2_blob_u32(b, c->lead);
}

static void load_console(hle_console *c, v2_blob_reader *r)
{
    c->x = v2_blob_get_u32(r);
    c->y = v2_blob_get_u32(r);
    c->color = v2_blob_get_u32(r);
    c->lead = v2_blob_get_u32(r);
}

bool v2_hle_save_state(const v2_hle *h, v2_blob *b, const char **why)
{
    for (size_t i = 0; i < DOS_MAX_FILES; ++i) {
        if (h->file[i].used) {
            *why = "a file is open";
            return false;
        }
    }
    if (h->wait.active) {
        *why = "a call waits for the drives";
        return false;
    }
    if (h->stopped) {
        *why = "the machine stopped";
        return false;
    }
    v2_blob_u16(b, STATE_VERSION);
    v2_blob_u32(b, (uint32_t)h->block_count);
    for (size_t i = 0; i < h->block_count; ++i) {
        v2_blob_u32(b, h->block[i].start);
        v2_blob_u32(b, h->block[i].end);
        v2_blob_u32(b, h->block[i].owner);
    }
    v2_blob_u32(b, h->memory_end);
    v2_blob_u32(b, (uint32_t)h->process_count);
    for (size_t i = 0; i < h->process_count; ++i) {
        const dos_process *p = &h->process[i];

        v2_blob_u32(b, p->psp);
        v2_blob_string(b, p->name);
        v2_blob_u32(b, p->entry);
        v2_blob_u32(b, p->program_end);
        v2_blob_u32(b, p->block_end);
        v2_blob_u32(b, p->command_line);
        v2_blob_u32(b, p->environment);
        v2_blob_u32(b, p->usp);
        v2_blob_u32(b, p->ssp);
        v2_blob_u16(b, p->sr);
        v2_blob_u32(b, p->return_pc);
    }
    v2_blob_u32(b, h->current_drive);
    v2_blob_u32(b, h->dos_caller);
    save_console(&h->console, b);
    save_console(&h->shadow_console, b);
    v2_blob_bool(b, h->cursor_on);
    v2_blob_bool(b, h->font_size_warned);
    v2_blob_u32(b, h->apage);
    v2_blob_u32(b, (uint32_t)h->crt_mode);
    v2_blob_bytes(b, h->keys, sizeof h->keys);
    v2_blob_bytes(b, h->forced_keys, sizeof h->forced_keys);
    v2_blob_u32(b, h->start.stage);
    v2_blob_bool(b, h->start.developer_menu);
    v2_blob_bool(b, h->start.skip_opening);
    v2_blob_bool(b, h->start.music_mode);
    v2_blob_bool(b, h->start_seen);
    v2_blob_bool(b, h->glang_seen);
    v2_blob_u64(b, h->wait_cycles);
    v2_blob_u32(b, h->b_super_nested);
    for (unsigned d = 0; d < V2_FDD_DRIVES; ++d) {
        const v2_fdd_drive *drive = &h->fdd.drive[d];

        v2_blob_u32(b, drive->disk);
        v2_blob_u32(b, drive->next_disk);
        v2_blob_u32(b, drive->empty_checks);
        v2_blob_bool(b, drive->eject_inhibit);
    }
    v2_blob_u64(b, h->fdd.sectors_read);
    v2_blob_u64(b, h->fdd.sectors_written);
    v2_blob_u32(b, h->fdd.ejects);
    v2_blob_u64(b, h->fdd.busy_cycles);
    v2_blob_u64(b, h->fdd.commands);
    *why = b->failed ? "out of memory" : NULL;
    return !b->failed;
}

bool v2_hle_load_state(v2_hle *h, v2_blob_reader *r)
{
    uint32_t count;

    if (v2_blob_get_u16(r) != STATE_VERSION) {
        return false;
    }
    count = v2_blob_get_u32(r);
    if (count > DOS_MAX_BLOCKS) {
        return false;
    }
    h->block_count = count;
    for (size_t i = 0; i < count; ++i) {
        h->block[i].start = v2_blob_get_u32(r);
        h->block[i].end = v2_blob_get_u32(r);
        h->block[i].owner = v2_blob_get_u32(r);
    }
    h->memory_end = v2_blob_get_u32(r);
    count = v2_blob_get_u32(r);
    if (count > DOS_MAX_PROCESSES) {
        return false;
    }
    h->process_count = count;
    for (size_t i = 0; i < count; ++i) {
        dos_process *p = &h->process[i];

        p->psp = v2_blob_get_u32(r);
        v2_blob_get_string(r, p->name, sizeof p->name);
        p->entry = v2_blob_get_u32(r);
        p->program_end = v2_blob_get_u32(r);
        p->block_end = v2_blob_get_u32(r);
        p->command_line = v2_blob_get_u32(r);
        p->environment = v2_blob_get_u32(r);
        p->usp = v2_blob_get_u32(r);
        p->ssp = v2_blob_get_u32(r);
        p->sr = v2_blob_get_u16(r);
        p->return_pc = v2_blob_get_u32(r);
    }
    for (size_t i = 0; i < DOS_MAX_FILES; ++i) {
        free(h->file[i].data);
        memset(&h->file[i], 0, sizeof h->file[i]);
    }
    h->current_drive = v2_blob_get_u32(r);
    h->dos_caller = v2_blob_get_u32(r);
    load_console(&h->console, r);
    load_console(&h->shadow_console, r);
    h->cursor_on = v2_blob_get_bool(r);
    h->font_size_warned = v2_blob_get_bool(r);
    h->apage = v2_blob_get_u32(r);
    h->crt_mode = (int)(int32_t)v2_blob_get_u32(r);
    v2_blob_get_bytes(r, h->keys, sizeof h->keys);
    v2_blob_get_bytes(r, h->forced_keys, sizeof h->forced_keys);
    h->start.stage = v2_blob_get_u32(r);
    h->start.developer_menu = v2_blob_get_bool(r);
    h->start.skip_opening = v2_blob_get_bool(r);
    h->start.music_mode = v2_blob_get_bool(r);
    h->start_seen = v2_blob_get_bool(r);
    h->glang_seen = v2_blob_get_bool(r);
    memset(&h->wait, 0, sizeof h->wait);
    h->wait_cycles = v2_blob_get_u64(r);
    h->b_super_nested = v2_blob_get_u32(r);
    for (unsigned d = 0; d < V2_FDD_DRIVES; ++d) {
        v2_fdd_drive *drive = &h->fdd.drive[d];

        drive->disk = v2_blob_get_u32(r);
        drive->next_disk = v2_blob_get_u32(r);
        drive->empty_checks = v2_blob_get_u32(r);
        drive->eject_inhibit = v2_blob_get_bool(r);
        if (drive->disk > V2_DISK_SET_MAX || drive->next_disk > V2_DISK_SET_MAX) {
            return false;
        }
    }
    h->fdd.sectors_read = v2_blob_get_u64(r);
    h->fdd.sectors_written = v2_blob_get_u64(r);
    h->fdd.ejects = v2_blob_get_u32(r);
    h->fdd.busy_cycles = v2_blob_get_u64(r);
    h->fdd.commands = v2_blob_get_u64(r);
    h->glyph_length = 0;
    h->glyph_text[0] = '\0';
    return v2_blob_done(r);
}
