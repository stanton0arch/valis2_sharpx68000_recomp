/*
 * VBOOT, the boot program (game.h): it reads GLANG.A68 through the DOS,
 * unpacks it and runs it (the opening), then runs SND_XDRV.X and VAL1.Z.
 * Its start goes through the DOS (_OPEN, _READ, _EXEC) and stays
 * translated; rewritten here, its exception handlers (those of the overlays)
 * and its switches to supervisor mode, which keep D0, A1 and the stack
 * pointer in memory around IOCS _B_SUPER.
 *
 * VBOOT is relocated: its addresses are those of its listing.
 */
#include "valis2/game.h"

enum {
    KEPT_D0 = 0x8003E6, /* longs */
    KEPT_A1 = 0x8003EA,
    KEPT_SSP = 0x8003EE, /* the system stack pointer _B_SUPER returned */
    KEPT_SP = 0x8003F2
};

/*
 * D0, A1 and the stack pointer (the game's, at the routine's entry) kept in
 * memory, _B_SUPER called with A1, the stack pointer put back (the system
 * already leaves it as it was), D0 and A1 back.
 */
static void super_call(v2r_ctx *r, uint32_t a1, bool enter)
{
    const uint32_t d0 = v2r_d(r, 0);
    const uint32_t kept_a1 = v2r_a(r, 1);

    v2r_wr32(r, v2r_address(r, KEPT_D0), d0);
    v2r_wr32(r, v2r_address(r, KEPT_A1), kept_a1);
    v2r_wr32(r, v2r_address(r, KEPT_SP), v2r_a(r, 7));
    v2r_set_a(r, 1, a1);
    v2r_iocs(r, 0xFFFFFF81u); /* _B_SUPER */
    if (enter) {
        v2r_wr32(r, v2r_address(r, KEPT_SSP), v2r_d(r, 0));
    }
    v2r_set_a(r, 1, v2r_rd32(r, v2r_address(r, KEPT_A1)));
    v2r_set_d(r, 0, v2r_rd32(r, v2r_address(r, KEPT_D0)));
}

/* Supervisor mode (A1 = 0), the system stack pointer kept. */
static void boot_super_enter(v2r_ctx *r)
{
    super_call(r, 0, true);
}

/* Back to user mode with the system stack pointer kept. */
static void boot_super_leave(v2r_ctx *r)
{
    super_call(r, v2r_rd32(r, v2r_address(r, KEPT_SSP)), false);
}

#define S(entry, run) {"VBOOT", entry, run, #run, NULL, 0, false, 0, false}
#define H(entry, run) {"VBOOT", entry, run, #run, NULL, 0, false, 0, true}

/* Not rewritten: the start ($800000), made of DOS calls. */
const v2r_routine v2_boot_table[] = {
    H(0x800104, overlay_nmi),      H(0x80010C, overlay_return),   H(0x80010E, overlay_error),
    S(0x800368, boot_super_enter), S(0x80039A, boot_super_leave),
};

const size_t v2_boot_table_count = sizeof v2_boot_table / sizeof v2_boot_table[0];
