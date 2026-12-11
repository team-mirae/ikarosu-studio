/* Stand-in for PFU's updater at 0x08000000, for QEMU smoke tests only (never on hardware).
 * First boot: jump to the image at 0x08008400. After a reset: report words A, B and the ownership word through
 * semihosting and exit QEMU (status 0 if B holds the "stay in updater" request, 1 otherwise). */
    .syntax unified
    .thumb
    .section .text
    .word 0x20008000
    .word reset + 1
    .space 0x400 - 8, 0
reset:
    ldr r4, =0x2000FFF4        /* boot counter: reserved word, our image never touches it */
    ldr r5, [r4]
    ldr r6, =0x5354554D        /* "MUTS" marks a second boot */
    cmp r5, r6
    beq report
    str r6, [r4]
    ldr r0, =0x08008400
    ldr r1, [r0]
    msr msp, r1
    ldr r1, [r0, #4]
    bx r1
report:
    adr r1, msg_after
    bl puts
    ldr r4, =0x2000FFF0
    ldr r0, [r4]
    bl puthex
    ldr r0, [r4, #8]
    bl puthex
    ldr r0, [r4, #12]
    bl puthex
    ldr r0, [r4, #12]
    ldr r1, =0x0D15EA5E
    cmp r0, r1
    ite eq
    moveq r1, #0
    movne r1, #1
    ldr r2, =0x20026
    cmp r1, #0
    it ne
    ldrne r2, =0x20024          /* ADP_Stopped_InternalError */
    /* SYS_EXIT_EXTENDED: r1 -> {reason, status} */
    sub sp, #8
    str r2, [sp]
    str r1, [sp, #4]
    mov r1, sp
    movs r0, #0x20
    bkpt 0xab
1:  b 1b
puts:                          /* r1 = string */
    movs r0, #0x04
    bkpt 0xab
    bx lr
puthex:                        /* r0 = value: prints 8 hex digits and a space */
    push {r4, lr}
    ldr r1, =0x20000100        /* scratch in RAM */
    movs r2, #8
2:  lsrs r3, r0, #28
    cmp r3, #10
    ite lt
    addlt r3, r3, #'0'
    addge r3, r3, #('a' - 10)
    strb r3, [r1], #1
    lsls r0, r0, #4
    subs r2, r2, #1
    bne 2b
    movs r3, #' '
    strb r3, [r1], #1
    movs r3, #0
    strb r3, [r1]
    ldr r1, =0x20000100
    bl puts
    pop {r4, pc}
    .align 2
msg_after: .asciz "after reset: own A B = "
    .align 2
    .ltorg
