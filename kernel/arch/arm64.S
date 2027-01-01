.text
.globl switch_root, switch_end
.hidden switch_end
// Identity mapped on both sides. No data accesses with stage 1 disabled.
.balign 64
switch_root:
    adr x2, vectors
    msr vbar_el1, x2
    mrs x3, sctlr_el1
    bic x4, x3, #1
    mov x5, #0xff               // MAIR[0] = normal WBWA, [1] = Device-nGnRnE
    dsb sy
    isb
    msr sctlr_el1, x4
    isb
    msr ttbr0_el1, x0
    msr ttbr1_el1, xzr
    msr mair_el1, x5
    msr tcr_el1, x1
    isb
    tlbi vmalle1
    dsb sy
    isb
    msr sctlr_el1, x3
    isb
    ret
switch_end:

// EL1h synchronous (0x200) and IRQ (0x280).
.balign 2048
vectors:
    .rept 4
    b exception_halt
    .balign 128
    .endr
    b synchronous
    .balign 128
    b interrupt
    .balign 128
    .rept 10
    b exception_halt
    .balign 128
    .endr
nested:
    .rept 16
    b exception_halt
    .balign 128
    .endr

synchronous:
    sub sp, sp, #288
    stp x0, x1, [sp]
    mov w1, #0
    b save
interrupt:
    sub sp, sp, #288
    stp x0, x1, [sp]
    mov w1, #1
save:
    adr x0, nested
    msr vbar_el1, x0
    isb
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    stp x18, x19, [sp, #144]
    stp x20, x21, [sp, #160]
    stp x22, x23, [sp, #176]
    stp x24, x25, [sp, #192]
    stp x26, x27, [sp, #208]
    stp x28, x29, [sp, #224]
    add x0, sp, #288
    stp x30, x0, [sp, #240]
    mrs x0, elr_el1
    mrs x2, spsr_el1
    stp x0, x2, [sp, #256]
    cbnz w1, 1f
    mrs x0, esr_el1
    mrs x1, far_el1
    stp x0, x1, [sp, #272]
    mov x0, sp
    bl arm_exception
    b 2f
1:
    mov x0, sp
    bl arm_irq
2:
    ldp x0, x1, [sp, #256]
    msr elr_el1, x0
    msr spsr_el1, x1
    ldr x30, [sp, #240]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x9, [sp, #64]
    ldp x10, x11, [sp, #80]
    ldp x12, x13, [sp, #96]
    ldp x14, x15, [sp, #112]
    ldp x16, x17, [sp, #128]
    ldp x18, x19, [sp, #144]
    ldp x20, x21, [sp, #160]
    ldp x22, x23, [sp, #176]
    ldp x24, x25, [sp, #192]
    ldp x26, x27, [sp, #208]
    ldp x28, x29, [sp, #224]
    adr x0, vectors
    msr vbar_el1, x0
    isb
    ldp x0, x1, [sp], #288
    eret

.globl exception_halt, halt_loop
exception_halt:
    msr daifset, #15
    dsb sy
halt_loop:
    wfi
    b halt_loop

.globl probe_absent, probe_readonly, probe_confirmed
probe_absent:
    ldr x1, [x0]
    mov w0, wzr
    ret
probe_readonly:
    str xzr, [x0]
    mov w0, wzr
    ret
probe_confirmed:
    mov w0, #1
    ret

// Both probes save the caller and check the same stack canary and GPRs.
.macro prepare_probe
    sub sp, sp, #128
    stp x18, x19, [sp, #16]
    stp x20, x21, [sp, #32]
    stp x22, x23, [sp, #48]
    stp x24, x25, [sp, #64]
    stp x26, x27, [sp, #80]
    stp x28, x29, [sp, #96]
    str x30, [sp, #112]
    mov x29, sp
    str x0, [sp, #8]
    mov x0, #0x123
    str x0, [sp]
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,30
    mov x\n, #(0x100+\n)
    .endr
.endm

.globl irq_work, irq_begin, irq_end
irq_work:
    prepare_probe
    ldr x0, [sp, #8]
    mov x1, #65536
    cmp xzr, xzr
    msr daifclr, #2
irq_begin:
    add x0, x0, #1
    sub x1, x1, #1
    cbnz x1, irq_begin
    mrs x1, daif
    msr daifset, #2
irq_end:
    b.ne failed
    b.cc failed
    b.mi failed
    b.vs failed
    and x1, x1, #0x3c0
    cmp x1, #0x340
    b.ne failed
    ldr x1, [sp, #8]
    add x1, x1, #65536
    cmp x0, x1
    b.ne failed
    mov x0, #0x100
    mov x1, #0x101
    b check_probe

.globl probe_breakpoint, breakpoint_site, breakpoint_resume
probe_breakpoint:
    prepare_probe
    cmp xzr, xzr
breakpoint_site:
    brk #9
breakpoint_resume:
    b.ne failed
    b.cc failed
    b.mi failed
    b.vs failed
check_probe:
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,30
    cmp x\n, #(0x100+\n)
    b.ne failed
    .endr
    cmp sp, x29
    b.ne failed
    ldr x0, [sp]
    cmp x0, #0x123
    b.ne failed
    mrs x0, daif
    and x0, x0, #0x3c0
    cmp x0, #0x3c0
    cset w0, eq
    b restore
failed:
    mov w0, wzr
restore:
    ldp x18, x19, [sp, #16]
    ldp x20, x21, [sp, #32]
    ldp x22, x23, [sp, #48]
    ldp x24, x25, [sp, #64]
    ldp x26, x27, [sp, #80]
    ldp x28, x29, [sp, #96]
    ldr x30, [sp, #112]
    add sp, sp, #128
    ret
