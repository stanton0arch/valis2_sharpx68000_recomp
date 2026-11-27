; Test program of tests/test_cpu.c (k_trap), assembled with:
;   vasmm68k_mot -quiet -no-opt -m68000 -Fbin -o trap.bin trap.s

        org     $1000
        move.l  #handler,($8C).l
        moveq   #0,d6
        move.l  a7,d5
        trap    #3
        addq.l  #1,d6
        move.l  a7,d4
        jmp     $E200
handler:
        moveq   #10,d6
        rte
