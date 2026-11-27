; Test program of tests/test_cpu.c (k_chk), assembled with:
;   vasmm68k_mot -quiet -no-opt -m68000 -Fbin -o chk.bin chk.s

        org     $1000
        moveq   #10,d0
        chk.w   #5,d0
        jmp     $E200
