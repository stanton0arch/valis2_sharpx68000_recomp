; Test program of tests/test_cpu.c (k_privilege), assembled with:
;   vasmm68k_mot -quiet -no-opt -m68000 -Fbin -o privilege.bin privilege.s

        org     $1000
        move    #$0000,sr
        move    #$2700,sr
        jmp     $E200
