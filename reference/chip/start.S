; The beginning of a program for the ATmega328P: 26 jumps, a stack, and then main().
; (Between .init2 and .init9 the compiler's own library fills the memory.)
    .section .vectors,"ax",@progbits
    .global __vectors
__vectors:
    jmp begin
    .altmacro
    .macro one n
    .weak __vector_\n
    .set __vector_\n, begin
    jmp __vector_\n
    .endm
    .set k, 1
    .rept 25
    one %k
    .set k, k + 1
    .endr
    .section .init2,"ax",@progbits
begin:
    clr r1
    out 0x3f, r1
    ldi r28, 0xff
    ldi r29, 0x08
    out 0x3e, r29
    out 0x3d, r28
    .section .init9,"ax",@progbits
    call main
2:  rjmp 2b
