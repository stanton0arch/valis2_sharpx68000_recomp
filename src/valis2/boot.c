/*
 * VBOOT, the boot program (game.h): it reads GLANG.A68 through the DOS,
 * unpacks it and runs it (the opening), then runs SND_XDRV.X and VAL1.Z.
 * Its start goes through the DOS (_OPEN, _READ, _EXEC) and stays
 * translated; rewritten here, its exception handlers (those of the overlays)
 * and its switches to supervisor mode, which keep D0, A1 and the stack
 * pointer in memory around IOCS _B_SUPER. The sound driver SND_XDRV has the
 * same two switches, used once as it installs itself (the rest of its start
 * goes through the DOS too: _PRINT, _OPEN, _READ, _KEEPPR).
 *
 * VBOOT and SND_XDRV are relocated: their addresses are those of their listings.
 */
#include "valis2/game.h"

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

/* Not rewritten: the starts (VBOOT $800000, SND_XDRV $900000 and $9000EA), made of DOS calls. */
const v2r_routine v2_boot_table[] = {
    H(0x800104, overlay_nmi),
    H(0x80010C, overlay_return),
    H(0x80010E, overlay_error),
    S("VBOOT", 0x800368, boot_super_enter, &k_vboot),
    S("VBOOT", 0x80039A, boot_super_leave, &k_vboot),
    S("SND_XDRV", 0x901B40, boot_super_enter, &k_snd_xdrv),
    S("SND_XDRV", 0x901B72, boot_super_leave, &k_snd_xdrv),
};

const size_t v2_boot_table_count = sizeof v2_boot_table / sizeof v2_boot_table[0];
