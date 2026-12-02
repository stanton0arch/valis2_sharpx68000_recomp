/*
 * VBOOT, the boot program (game.h): it reads GLANG.A68 through the DOS,
 * unpacks it and runs it (the opening), then runs SND_XDRV.X and VAL1.Z
 * (DOS _EXEC), each to its end, and ends. Rewritten here: its start, its
 * exception handlers (those of the overlays) and its switches to supervisor
 * mode, which keep D0, A1 and the stack pointer in memory around IOCS
 * _B_SUPER. The start of the sound driver SND_XDRV too: it prints its
 * banner, reads its four files through the DOS (the songs, the voices, the
 * sound effects, its handler), installs its TRAP #0 and stays resident
 * (_KEEPPR); it has the same two switches, used once as it installs itself.
 *
 * VBOOT and SND_XDRV are relocated: their addresses are those of their listings.
 */
#include "valis2/game.h"

/* VBOOT's start: its data and the DOS calls of its listing. */
enum {
    VB_STACK = 0x8007F6,       /* the top of its stack (the end of its bss) */
    VB_GLANG_NAME = 0x8003CA,  /* "GLANG.A68" */
    VB_SND_XDRV_NAME = 0x8003D4,
    VB_VAL1_NAME = 0x8003DF,
    VB_NMI = 0x800104,         /* its exception handlers */
    VB_RETURN = 0x80010C,
    VB_ERROR = 0x80010E,
    VB_UNPACK = 0x80014E,      /* the opening unpacked (LZSS, lzss.c) */
    VB_SUPER_ENTER = 0x800368,
    VB_SUPER_LEAVE = 0x80039A,
    VB_DOS_SETBLOCK = 0x800010,
    VB_DOS_OPEN = 0x800090,
    VB_DOS_READ = 0x8000A4,
    VB_DOS_CLOSE = 0x8000AC,
    VB_DOS_EXEC_SND_XDRV = 0x8000EC,
    VB_DOS_EXEC_VAL1 = 0x8000FC,
    VB_DOS_EXIT = 0x800102,
    GLANG_PACKED = 0xE60000,   /* text VRAM: where GLANG.A68 is read */
    GLANG_HEADER = 0x03FFE4    /* GLANG unpacked: its .Z header, which branches to its text */
};

/* The vectors VBOOT points at its handlers (TRAP #14 twice: the second one stays). */
static const struct {
    uint32_t vector;
    uint32_t handler;
} k_vboot_vectors[] = {
    {0x7C, VB_NMI},    {0xA0, VB_RETURN}, {0xA4, VB_RETURN}, {0xA8, VB_RETURN},
    {0xAC, VB_RETURN}, {0xB0, VB_RETURN}, {0xB8, VB_RETURN}, {0xB8, VB_ERROR},
};

/* An IOCS call made with MOVEQ #n,D0 (D0 sign-extended). */
static void boot_iocs(v2r_ctx *r, int8_t number)
{
    v2r_iocs(r, (uint32_t)(int32_t)number);
}

/* _EXEC (load and run) of a program of the boot disk, its name in VBOOT's data. */
static void boot_exec(v2r_ctx *r, uint32_t name, uint32_t call)
{
    v2r_push32(r, 0);                     /* environment: the parent's */
    v2r_push32(r, 0);                     /* command line: none */
    v2r_push32(r, v2r_address(r, name));  /* the program */
    v2r_push16(r, 0);                     /* mode 0: load and run */
    v2r_dos(r, call);
    v2r_drop(r, 14);
}

/*
 * $800000: the boot program. Its memory block cut down to the program, the
 * system's boot information waited for, the keys and the mouse cursor set,
 * the drives checked; in supervisor mode, its exception handlers set; then
 * GLANG.A68 read into text VRAM, unpacked to $3FFE4 and run (the opening),
 * in user mode again; the text palette set; SND_XDRV and VAL1 run; the end.
 */
static void vboot_start(v2r_ctx *r)
{
    uint32_t handle;

    v2r_set_stack(r, v2r_address(r, VB_STACK));
    /* A0: its memory block, A1: the end of the program. */
    v2r_set_a(r, 1, v2r_a(r, 1) - v2r_a(r, 0));
    v2r_push32(r, v2r_a(r, 1) - 0x10u); /* the size */
    v2r_push32(r, v2r_a(r, 0) + 0x10u); /* the block (past the memory header) */
    v2r_dos(r, VB_DOS_SETBLOCK);
    v2r_drop(r, 8);
    do {
        boot_iocs(r, -0x72); /* _BOOTINF */
        v2r_set_d16(r, 0, (uint16_t)(v2r_d(r, 0) & 0xFFu));
    } while ((v2r_d(r, 0) & 0xFFFFu) != 0x90u);
    v2r_set_d(r, 1, 0);
    boot_iocs(r, 0x7D); /* _SKEY_MOD: the soft keyboard off */
    boot_iocs(r, 0x72); /* _MS_CUROF */
    v2r_set_d(r, 2, 2);
    v2r_set_d16(r, 1, 0x9000);
    boot_iocs(r, 0x4E); /* _B_DRVCHK: drive 0 */
    v2r_call(r, VB_SUPER_ENTER);
    for (size_t i = 0; i < sizeof k_vboot_vectors / sizeof k_vboot_vectors[0]; ++i) {
        v2r_wr32(r, k_vboot_vectors[i].vector, v2r_address(r, k_vboot_vectors[i].handler));
    }

    /* GLANG.A68 read whole, then unpacked (a loading scope, native/rewrite.h). */
    v2r_loading_begin(r);
    v2r_push16(r, 0); /* read only */
    v2r_push32(r, v2r_address(r, VB_GLANG_NAME));
    handle = v2r_dos(r, VB_DOS_OPEN);
    v2r_drop(r, 6);
    v2r_set_d16(r, 7, (uint16_t)handle);
    v2r_push32(r, 0xFFFFFF);
    v2r_push32(r, GLANG_PACKED);
    v2r_push16(r, (uint16_t)v2r_d(r, 7));
    v2r_dos(r, VB_DOS_READ);
    v2r_drop(r, 10);
    v2r_push16(r, (uint16_t)v2r_d(r, 7));
    v2r_dos(r, VB_DOS_CLOSE);
    v2r_drop(r, 2);

    /* Unpacked, then run (its watched header first). */
    v2r_set_a(r, 1, GLANG_PACKED);
    v2r_set_a(r, 2, GLANG_HEADER);
    v2r_call(r, VB_UNPACK);
    v2r_loading_end(r);
    v2r_call(r, VB_SUPER_LEAVE);
    v2r_call(r, GLANG_HEADER);

    /* Text palettes 1 to 3 black (_TPALET). */
    for (uint32_t palette = 1; palette <= 3; ++palette) {
        v2r_set_d(r, 2, 0);
        v2r_set_d(r, 1, palette);
        boot_iocs(r, 0x13);
    }
    boot_exec(r, VB_SND_XDRV_NAME, VB_DOS_EXEC_SND_XDRV);
    boot_exec(r, VB_VAL1_NAME, VB_DOS_EXEC_VAL1);
    v2r_dos(r, VB_DOS_EXIT);
}

/* VBOOT taken up again from a state of the game, waiting for VAL1 to end: its end. */
static void vboot_resumed(v2r_ctx *r)
{
    v2r_drop(r, 14); /* the arguments of the _EXEC of VAL1 */
    v2r_dos(r, VB_DOS_EXIT);
}

const v2r_resume v2_boot_resumes[] = {
    {"VBOOT", 0x800000, V2R_RESUME_DOS, VB_DOS_EXEC_VAL1, vboot_resumed},
};

const size_t v2_boot_resumes_count = sizeof v2_boot_resumes / sizeof v2_boot_resumes[0];

/* SND_XDRV's start: its data, its files, the DOS calls of its listing. */
enum {
    SX_A1 = 0x9025E6,          /* longs: A1 and A4 as the program was entered */
    SX_A4 = 0x9025EA,
    SX_BANNER = 0x901BA2,      /* its banner, printed */
    SX_HANDLE = 0x9025D6,      /* word: the handle of the file being read */
    SX_FILE_SIZE = 0x9025D8,   /* long: the bytes last read */
    SX_SOUND_OFF = 0x9025DC,   /* word */
    SX_TRAP0 = 0x9025DE,       /* longs: the vectors of TRAP #0 and TRAP #1 found */
    SX_TRAP1 = 0x9025E2,
    SX_NEW_TRAP0 = 0x900152,   /* its own TRAP #0 */
    SX_SUPER_ENTER = 0x901B40,
    SX_SUPER_LEAVE = 0x901B72,
    SX_SETUP = 0x90157A,       /* its sound chips set up (sound_drivers.c) */
    SX_LOAD = 0x9000EA,        /* a file read whole (below) */
    SX_TABLE = 0x90011E,       /* a table of the parts of a file read made */
    SX_HANDLER = 0x9001E0,     /* its handler set up */
    SX_DOS_PRINT = 0x90001A,
    SX_DOS_KEEPPR = 0x9000E8,
    SX_DOS_OPEN = 0x9000EE,
    SX_DOS_READ = 0x900106,
    SX_DOS_CLOSE = 0x900118
};

/* Its four files: the name and where it goes; a table is made of the second and the third. */
static const struct {
    uint32_t name;
    uint32_t buffer;
    bool table;
} k_snd_xdrv_files[] = {
    {0x901BEF, 0x9051EE, false},
    {0x901BFA, 0x913564, true},
    {0x901C0F, 0x92B164, true},
    {0x901C1C, 0x911364, false},
};

/* What the driver's core is told as it installs (TRAP #0 with D0 negative, A1 a buffer). */
static const struct {
    int8_t function;
    uint32_t buffer;
} k_snd_xdrv_buffers[] = {
    {-3, 0x9025EE}, {-4, 0x915564}, {-5, 0x913364}, {-6, 0x92AF64}, {-7, 0x911364},
};

/* $9000EA: the file named at A0 read whole to A1 (_OPEN, _READ, _CLOSE); its size kept. */
static void snd_xdrv_load(v2r_ctx *r)
{
    v2r_push16(r, 0); /* read only */
    v2r_push32(r, v2r_a(r, 0));
    v2r_wr16(r, v2r_address(r, SX_HANDLE), (uint16_t)v2r_dos(r, SX_DOS_OPEN));
    v2r_drop(r, 6);
    v2r_push32(r, 0xFFFFFF);
    v2r_push32(r, v2r_a(r, 1));
    v2r_push16(r, v2r_rd16(r, v2r_address(r, SX_HANDLE)));
    v2r_wr32(r, v2r_address(r, SX_FILE_SIZE), v2r_dos(r, SX_DOS_READ));
    v2r_drop(r, 10);
    v2r_push16(r, v2r_rd16(r, v2r_address(r, SX_HANDLE)));
    v2r_dos(r, SX_DOS_CLOSE);
    v2r_drop(r, 2);
}

/*
 * $900000: the sound driver installs itself. In supervisor mode: its banner
 * printed, the sound chips set up, its four files read, its handler set up,
 * the buffers given to its core, the vectors of TRAP #0 and TRAP #1 kept and
 * its own TRAP #0 set; then back to user mode, and it stays resident
 * (_KEEPPR: the program up to A1 kept, A4 its start).
 */
static void snd_xdrv_start(v2r_ctx *r)
{
    uint32_t a1;
    uint32_t a4;

    v2r_wr32(r, v2r_address(r, SX_A1), v2r_a(r, 1));
    v2r_wr32(r, v2r_address(r, SX_A4), v2r_a(r, 4));
    v2r_push32(r, v2r_a(r, 4)); /* MOVEM.L A1/A4,-(SP) */
    v2r_push32(r, v2r_a(r, 1));
    v2r_call(r, SX_SUPER_ENTER);
    v2r_push32(r, v2r_address(r, SX_BANNER));
    v2r_dos(r, SX_DOS_PRINT);
    v2r_drop(r, 4);
    v2r_loading_begin(r); /* up to its handler and buffers made ready (native/rewrite.h) */
    v2r_call(r, SX_SETUP);
    for (size_t i = 0; i < sizeof k_snd_xdrv_files / sizeof k_snd_xdrv_files[0]; ++i) {
        v2r_set_a(r, 0, v2r_address(r, k_snd_xdrv_files[i].name));
        v2r_set_a(r, 1, v2r_address(r, k_snd_xdrv_files[i].buffer));
        v2r_call(r, SX_LOAD);
        if (k_snd_xdrv_files[i].table) {
            v2r_call(r, SX_TABLE);
        }
    }
    v2r_call(r, SX_HANDLER);
    for (size_t i = 0; i < sizeof k_snd_xdrv_buffers / sizeof k_snd_xdrv_buffers[0]; ++i) {
        v2r_set_a(r, 1, v2r_address(r, k_snd_xdrv_buffers[i].buffer));
        v2r_set_d(r, 0, (uint32_t)(int32_t)k_snd_xdrv_buffers[i].function);
        v2r_trap(r, 0);
    }
    v2r_set_d(r, 0, 0xFFFFFFF4u); /* -12: D1 = -1 */
    v2r_set_d(r, 1, 0xFFFFFFFFu);
    v2r_trap(r, 0);
    v2r_loading_end(r);
    v2r_wr32(r, v2r_address(r, SX_TRAP0), v2r_rd32(r, 0x80));
    v2r_wr32(r, v2r_address(r, SX_TRAP1), v2r_rd32(r, 0x84));
    v2r_wr32(r, 0x80, v2r_address(r, SX_NEW_TRAP0));
    v2r_wr32(r, 0x84, v2r_rd32(r, v2r_address(r, SX_TRAP0)));
    v2r_wr16(r, v2r_address(r, SX_SOUND_OFF), 0);
    v2r_call(r, SX_SUPER_LEAVE);
    a1 = v2r_rd32(r, v2r_a(r, 7)); /* MOVEM.L (SP)+,A1/A4 */
    a4 = v2r_rd32(r, v2r_a(r, 7) + 4u);
    v2r_drop(r, 8);
    v2r_set_a(r, 1, a1 - a4);
    v2r_set_a(r, 4, a4);
    v2r_push16(r, 0x80);          /* exit code */
    v2r_push32(r, v2r_a(r, 1));   /* bytes kept */
    v2r_dos(r, SX_DOS_KEEPPR);
}

/* Where a program keeps D0, A1, the system stack pointer _B_SUPER returned and its own (longs). */
typedef struct super_keep {
    uint32_t d0, a1, ssp, sp;
} super_keep;

static const super_keep k_vboot = {0x8003E6, 0x8003EA, 0x8003EE, 0x8003F2};
static const super_keep k_snd_xdrv = {0x936756, 0x93675A, 0x93675E, 0x936762};

/*
 * D0, A1 and the stack pointer (the game's, at the routine's entry) kept in
 * memory, _B_SUPER called with A1, the stack pointer put back (the system
 * already leaves it as it was), D0 and A1 back.
 */
static void super_call(v2r_ctx *r, const super_keep *k, uint32_t a1, bool enter)
{
    const uint32_t d0 = v2r_d(r, 0);
    const uint32_t kept_a1 = v2r_a(r, 1);

    v2r_wr32(r, v2r_address(r, k->d0), d0);
    v2r_wr32(r, v2r_address(r, k->a1), kept_a1);
    v2r_wr32(r, v2r_address(r, k->sp), v2r_a(r, 7));
    v2r_set_a(r, 1, a1);
    v2r_iocs(r, 0xFFFFFF81u); /* _B_SUPER */
    if (enter) {
        v2r_wr32(r, v2r_address(r, k->ssp), v2r_d(r, 0));
    }
    v2r_set_a(r, 1, v2r_rd32(r, v2r_address(r, k->a1)));
    v2r_set_d(r, 0, v2r_rd32(r, v2r_address(r, k->d0)));
}

/* Supervisor mode (A1 = 0), the system stack pointer kept. */
static void boot_super_enter(v2r_ctx *r)
{
    super_call(r, v2r_data(r), 0, true);
}

/* Back to user mode with the system stack pointer kept. */
static void boot_super_leave(v2r_ctx *r)
{
    const super_keep *k = v2r_data(r);

    super_call(r, k, v2r_rd32(r, v2r_address(r, k->ssp)), false);
}

#define S(module, entry, run, keep) {module, entry, run, #run, keep, 0, false, 0, false, false}
#define H(entry, run) {"VBOOT", entry, run, #run, NULL, 0, false, 0, true, false}
/* Made of DOS calls, never comparable: attached only while the rewrites run. */
#define D(module, entry, run, scratch) {module, entry, run, #run, NULL, scratch, false, 0, false, true}

const v2r_routine v2_boot_table[] = {
    D("VBOOT", 0x800000, vboot_start, 0),
    H(0x800104, overlay_nmi),
    H(0x80010C, overlay_return),
    H(0x80010E, overlay_error),
    S("VBOOT", 0x800368, boot_super_enter, &k_vboot),
    S("VBOOT", 0x80039A, boot_super_leave, &k_vboot),
    D("SND_XDRV", 0x900000, snd_xdrv_start, 0),
    D("SND_XDRV", 0x9000EA, snd_xdrv_load, V2R_D0),
    S("SND_XDRV", 0x901B40, boot_super_enter, &k_snd_xdrv),
    S("SND_XDRV", 0x901B72, boot_super_leave, &k_snd_xdrv),
};

const size_t v2_boot_table_count = sizeof v2_boot_table / sizeof v2_boot_table[0];
