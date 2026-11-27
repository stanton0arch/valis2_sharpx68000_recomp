; Test program of tests/test_cpu.c (k_zerodiv), assembled with:
;   vasmm68k_mot -quiet -no-opt -m68000 -Fbin -o zerodiv.bin zerodiv.s

        org     $1000
        moveq   #1,d0
        divu.w  #0,d0
        jmp     $E200
