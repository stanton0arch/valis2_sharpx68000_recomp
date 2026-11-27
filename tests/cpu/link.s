; Test program of tests/test_cpu.c (k_link), assembled with:
;   vasmm68k_mot -quiet -no-opt -m68000 -Fbin -o link.bin link.s

        org     $1000
        lea     $5000,a6
        link    a6,#-8
        move.l  a6,d0
        move.l  a7,d1
        unlk    a6
        move.l  a6,d2
        move.l  a7,d3
        jmp     $E200
