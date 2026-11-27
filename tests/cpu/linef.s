; Test program of tests/test_cpu.c (k_linef), assembled with:
;   vasmm68k_mot -quiet -no-opt -m68000 -Fbin -o linef.bin linef.s

        org     $1000
        nop
        dc.w    $FF09
        jmp     $E200
