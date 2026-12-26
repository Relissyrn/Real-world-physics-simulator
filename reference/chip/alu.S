; Every instruction that calculates, with every operand that it can have: a sum over all results.
    .equ SREG, 0x3f
    .macro sum r              ; a = rotl(a) ^ r, b += a   (a: r8, r9; b: r10, r11)
    lsl r8
    rol r9
    adc r8, r2
    eor r8, \r
    add r10, r8
    adc r11, r9
    .endm
    .org 0
    clr r2
    ldi r28, 0x00            ; the sums go to 0x100, four bytes each
    ldi r29, 0x01
    ldi r30, pm_lo8(two)
    ldi r31, pm_hi8(two)
1:  rcall fresh              ; two registers: 65536 pairs, each with C and Z in all four ways
    clr r12
2:  clr r13
3:  clr r14
4:  mov r20, r12
    mov r21, r13
    clr r0
    clr r1
    out SREG, r14
    icall
    in r15, SREG
    sum r20
    sum r15
    sum r0
    sum r1
    inc r14
    sbrs r14, 2
    rjmp 4b
    inc r13
    brne 3b
    inc r12
    brne 2b
    rcall keep
    cpi r30, pm_lo8(one)
    brne 1b
5:  rcall fresh              ; one register: 256 values, each with 64 sets of flags
    clr r12
6:  clr r14
7:  mov r20, r12
    out SREG, r14
    icall
    in r15, SREG
    sum r20
    sum r15
    inc r14
    sbrs r14, 6
    rjmp 7b
    inc r12
    brne 6b
    rcall keep
    cpi r30, pm_lo8(pair)
    brne 5b
8:  rcall fresh              ; a pair of registers: 65536 values
    clr r12
    clr r13
9:  movw r24, r12
    mov r16, r13
    andi r16, 63
    out SREG, r16
    icall
    in r15, SREG
    sum r24
    sum r25
    sum r15
    inc r12
    brne 9b
    inc r13
    brne 9b
    rcall keep
    cpi r30, pm_lo8(end)
    brne 8b
    ldi r16, 0x5a
    sts 0x8f0, r16           ; done
0:  rjmp 0b
fresh:
    ldi r16, 1
    mov r8, r16
    clr r9
    clr r10
    clr r11
    ret
keep:
    st Y+, r8
    st Y+, r9
    st Y+, r10
    st Y+, r11
    adiw r30, 2
    ret
two:
    .irp what, add, adc, sub, sbc, cp, cpc, and, or, eor, mul, muls, mulsu, fmul, fmuls, fmulsu, mov
    \what r20, r21
    ret
    .endr
one:
    .irp what, com, neg, swap, inc, dec, asr, lsr, ror
    \what r20
    ret
    .endr
    .irp k, 0, 1, 127, 128, 255
    subi r20, \k
    ret
    .endr
    .irp k, 0, 1, 127, 128, 255
    sbci r20, \k
    ret
    .endr
    .irp k, 0, 16, 128, 255
    cpi r20, \k
    ret
    .endr
    .irp k, 0, 0x81, 0xff
    andi r20, \k
    ret
    .endr
    .irp k, 0, 0x18, 0x80
    ori r20, \k
    ret
    .endr
pair:
    .irp k, 0, 1, 33, 63
    adiw r24, \k
    ret
    .endr
    .irp k, 0, 1, 33, 63
    sbiw r24, \k
    ret
    .endr
end:
