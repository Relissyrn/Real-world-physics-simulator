; What the other instructions do, and how many cycles each of them takes.
    .equ TIME, 0x84          ; timer 1 counts cycles
    .macro t code:vararg     ; one piece of code between two looks at the timer
    rcall ready
    lds r20, TIME
    lds r21, TIME + 1
    \code
    .endm
    .macro and code:vararg
    \code
    .endm
    .macro end
    lds r22, TIME
    lds r23, TIME + 1
    rcall note
    .endm
    .org 0
    rjmp begin
table:
    .byte 0x3c, 0xc3, 0x55, 0xaa
ready:                       ; X, Y and Z to the middle of 16 bytes 0xa0 to 0xaf at 0x180
    ldi r26, 0x80
    ldi r27, 0x01
    ldi r18, 0xa0
1:  st X+, r18
    inc r18
    cpi r18, 0xb0
    brne 1b
    ldi r26, 0x88
    movw r28, r26
    movw r30, r26
    ldi r18, 0x12
    ldi r19, 0x34
    ldi r24, 0xff
    ldi r25, 0x10
    clr r0
    out 0x1e, r0
    out 0x3f, r0
    ret
note:                        ; ten bytes for each: cycles, r18, r19, r24, r25, X, Y, Z (their low halves), the flags, where the stack is
    in r3, 0x3f
    in r8, 0x3d
    movw r6, r26
    movw r26, r4
    sub r22, r20
    subi r22, 4
    st X+, r22
    st X+, r18
    st X+, r19
    st X+, r24
    st X+, r25
    st X+, r6
    st X+, r28
    st X+, r30
    st X+, r3
    st X+, r8
    movw r4, r26
    ret
begin:
    ldi r16, 0
    mov r4, r16
    ldi r16, 2
    mov r5, r16              ; from 0x200 on
    ldi r16, 1
    sts 0x81, r16            ; timer 1 without a divider
    t
    end
    t nop
    end
    t movw r18, r24
    end
    t ld r18, X
    end
    t ld r18, X+
    end
    t ld r18, -X
    end
    t ld r18, Y+
    end
    t ld r18, -Y
    end
    t ldd r18, Y+5
    end
    t ld r18, Z+
    end
    t ld r18, -Z
    end
    t ldd r18, Z+7
    end
    t lds r18, 0x0183
    end
    t st X+, r19
    and ld r18, -X
    end
    t st -X, r19
    and ld r18, X
    end
    t st Y+, r19
    and ldd r18, Z+0
    end
    t st -Y, r19
    and ld r18, -Z
    end
    t std Y+3, r19
    and ldd r18, Z+3
    end
    t st Z+, r19
    and ld r18, X
    end
    t st -Z, r19
    and ld r18, -X
    end
    t std Z+4, r19
    and ldd r18, Y+4
    end
    t sts 0x0188, r19
    and ld r18, X
    end
    t push r19
    and pop r18
    end
    t ldi r30, lo8(table)
    and ldi r31, hi8(table)
    and lpm r18, Z+
    and lpm r19, Z
    end
    t ldi r30, lo8(table)
    and ldi r31, hi8(table)
    and lpm
    and mov r18, r0
    end
    t rjmp 1f
    and ldi r18, 0
1:  end
    t jmp 1f
    and ldi r18, 0
1:  end
    t rcall 1f
    and rjmp 2f
1:  ldi r18, 7
    ret
2:  end
    t call 1f
    and rjmp 2f
1:  ldi r18, 7
    ret
2:  end
    t ldi r30, pm_lo8(1f)
    and ldi r31, pm_hi8(1f)
    and ijmp
    and ldi r18, 0
1:  end
    t ldi r30, pm_lo8(1f)
    and ldi r31, pm_hi8(1f)
    and icall
    and rjmp 2f
1:  ldi r18, 7
    ret
2:  end
    t rcall 1f
    and rjmp 2f
1:  reti
2:  cli
    end
    t sec
    and brcs 1f
    and ldi r18, 0
1:  end
    t clc
    and brcs 1f
    and ldi r18, 0
1:  end
    t sez
    and brbc 1, 1f
    and brbs 1, 1f
    and ldi r18, 0
1:  end
    t sbrc r18, 0
    and ldi r18, 0
    end
    t sbrc r18, 1
    and ldi r18, 0
    end
    t sbrs r18, 0
    and lds r18, 0x0181
    end
    t sbrc r18, 0
    and lds r18, 0x0181
    end
    t cpse r18, r19
    and ldi r18, 0
    end
    t cpse r18, r18
    and ldi r18, 0
    end
    t cpse r18, r18
    and sts 0x0188, r19
    end
    t sbi 0x1e, 3
    and sbi 0x1e, 6
    and in r18, 0x1e
    and cbi 0x1e, 3
    and in r19, 0x1e
    end
    t sbic 0x1e, 3
    and ldi r18, 0
    end
    t sbis 0x1e, 3
    and ldi r18, 0
    end
    t sbic 0x1e, 3
    and lds r18, 0x0181
    end
    t out 0x1e, r19
    and in r18, 0x1e
    end
    t bst r18, 1
    and bld r19, 0
    end
    t adiw r26, 9
    and sbiw r30, 9
    end
    t mul r18, r19
    and movw r18, r0
    end
    t sec
    and sez
    and sen
    and sev
    and ses
    and seh
    and set
    and in r18, 0x3f
    and clc
    and clz
    and cln
    and clv
    and cls
    and clh
    and clt
    and in r19, 0x3f
    end
    t wdr
    end
    ldi r16, 0x5a
    sts 0x8f0, r16           ; done
0:  rjmp 0b
