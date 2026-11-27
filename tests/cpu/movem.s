; Test program of tests/test_cpu.c (k_movem), assembled with:
;   vasmm68k_mot -quiet -no-opt -m68000 -Fbin -o movem.bin movem.s

        org     $1000
        move.l  #$11112222,d0
        move.l  #$33334444,d1
        move.l  #$55556666,d2
        movea.l #$0000AAAA,a1
        lea     $3000,a0
        movem.l d0-d2/a1,-(a0)
        movem.w (a0)+,d3-d4
        lea     $3100,a2
        movem.l a2,-(a2)
        lea     $3200,a3
        move.l  #$FFFF8000,(a3)
        movem.w (a3),d5-d6
        lea     $3300,a4
        move.l  #$12345678,(a4)
        movem.l (a4)+,a4
        jmp     $E200
