/*
 * The busy waits of the game's code: loops that only let time pass, timed as
 * the 68000 takes them (the times of Motorola's manual, as the interpreter
 * and the translated code count them, instruction fetches included), so that
 * a rewrite says how long it waits (v2r_delay) as the routine's instructions
 * would take it.
 *
 * DBRA turns its count + 1 times: 10 cycles for each turn that branches back,
 * 14 for the last; Bcc.S 10 when it branches, 8 when it does not.
 */
#ifndef V2_VALIS2_DELAYS_H
#define V2_VALIS2_DELAYS_H

#include <stdint.h>

enum {
    T_NOP = 4,
    T_MOVEQ = 4,
    T_MOVE_W_IMM = 8,  /* MOVE.W #imm,Dn (MOVE.B too) */
    T_MOVE_L_IMM = 12, /* MOVE.L #imm,Dn */
    T_SUBQ_W = 4,      /* SUBQ.B/W #n,Dn */
    T_SUBQ_L = 8,      /* SUBQ.L #n,Dn */
    T_DBRA_BACK = 10,
    T_DBRA_OUT = 14,
    T_BCC_BACK = 10,
    T_BCC_OUT = 8,
    T_RTS = 16
};

/* `dbra dn,*` from count: the loop on itself. */
static inline uint64_t delay_dbra(uint32_t count)
{
    return (uint64_t)count * T_DBRA_BACK + T_DBRA_OUT;
}

/* `nop` then `dbra dn` back to it, from count. */
static inline uint64_t delay_nop_dbra(uint32_t count)
{
    return (uint64_t)(count + 1u) * T_NOP + delay_dbra(count);
}

/*
 * `move.w #inner,d1; nop; dbra d1; dbra d0` back to the move, from outer:
 * a nop loop of inner + 1 turns, outer + 1 times.
 */
static inline uint64_t delay_nop_loops(uint32_t outer, uint32_t inner)
{
    return (uint64_t)(outer + 1u) * (T_MOVE_W_IMM + delay_nop_dbra(inner)) + delay_dbra(outer);
}

/* `subq.l #1,dn; bne.s` back to it, from count (not 0): count turns. */
static inline uint64_t delay_subq_bne_l(uint32_t count)
{
    return (uint64_t)count * (T_SUBQ_L + T_BCC_BACK) - (T_BCC_BACK - T_BCC_OUT);
}

/* `move.l #count,dn` then that loop. */
static inline uint64_t delay_count_down(uint32_t count)
{
    return T_MOVE_L_IMM + delay_subq_bne_l(count);
}

/*
 * The scripts' WAIT(n), n not 0: `move.b #$10,d1; subq.b #1,d1; bne.s;
 * subq.w #1,d0; bne.s` from n: 244 cycles a unit.
 */
static inline uint64_t delay_script_wait(uint16_t n)
{
    const uint64_t unit = T_MOVE_W_IMM + 16u * (T_SUBQ_W + T_BCC_BACK) - (T_BCC_BACK - T_BCC_OUT) +
                          T_SUBQ_W + T_BCC_BACK;

    return (uint64_t)n * unit - (T_BCC_BACK - T_BCC_OUT);
}

#endif
