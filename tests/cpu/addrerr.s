; Test program of tests/test_cpu.c (k_addrerr), assembled with:
;   vasmm68k_mot -quiet -no-opt -m68000 -Fbin -o addrerr.bin addrerr.s

        org     $1000
        lea     $3001,a0
        move.w  (a0),d0
        jmp     $E200
