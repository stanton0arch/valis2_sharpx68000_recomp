; Test program of tests/test_cpu.c (k_smc), assembled with:
;   vasmm68k_mot -quiet -no-opt -m68000 -Fbin -o smc.bin smc.s

        org     $1000
        moveq   #0,d1
        moveq   #1,d2
loop:
patch:  moveq   #1,d0
        add.l   d0,d1
        move.w  #$7005,patch
        dbra    d2,loop
        jmp     $E200
