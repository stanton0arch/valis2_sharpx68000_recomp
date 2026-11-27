; Test program of tests/test_cpu.c (k_irq), assembled with:
;   vasmm68k_mot -quiet -no-opt -m68000 -Fbin -o irq.bin irq.s

        org     $1000
        move.l  #handler,($74).l
        moveq   #0,d5
        move    #$2500,sr
        move.l  d5,d4
        move    #$2400,sr
        nop
        jmp     $E200
handler:
        moveq   #77,d5
        move.w  (a7),d6
        rte
