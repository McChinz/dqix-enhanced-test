    .syntax unified
    .cpu arm946e-s
    .section .start, "ax"
    .arm
    .global _start
_start:
    ldr r0, =0x027E000A          @ DTCM at 0x027E0000, 16 KB; ITCM; both on
    mcr p15, 0, r0, c9, c1, 0
    mov r0, #0x10
    mcr p15, 0, r0, c9, c1, 1
    ldr r0, =0x00052078
    mcr p15, 0, r0, c1, c0, 0
    ldr r0, =params              @ the start-up code's work: copy each block of the list to where it runs
    ldmia r0, {r1, r2, r3}
1:  cmp r1, r2
    bhs 3f
    ldmia r1!, {r4, r5, r6}
2:  subs r5, r5, #4
    ldrge r7, [r3], #4
    strge r7, [r4], #4
    bgt 2b
    b 1b
3:  mov r0, #0x12                @ stacks: IRQ, then system
    orr r0, r0, #0xC0
    msr cpsr_c, r0
    ldr sp, =0x027E3FA0
    mov r0, #0x1F
    orr r0, r0, #0xC0
    msr cpsr_c, r0
    ldr sp, =0x027E3C00
    ldr r1, =main9
    blx r1
    b .
    .global irq_entry
irq_entry:                       @ OS_IrqHandler: the handler returns into OS_IrqHandler_ThreadSwitch
    stmfd sp!, {lr}
    ldr r0, =vblank_irq
    ldr lr, =0x01FF8068
    bx r0
    .ltorg
params:                          @ SDK module parameters, found by the "nitrocode" words after them
    .word list, list_end, __blocks, 0, 0, 0, 0x04027531
    .word 0xDEC00621, 0x2106C0DE
list:
    .word 0x01FF8000, 0x80, 0
#ifdef HIGH
    .word 0x027B0000, 0x20, 0
#endif
list_end:
    .section .cpctx, "ax"        @ the SDK's divider save / restore helpers (called by the runtime)
    bx lr
    .space 0x3C
    bx lr
    .section .blocks, "a"
    .space 0x80
#ifdef HIGH
    .word 0x8BADF00D
    .space 0x1C
#endif
