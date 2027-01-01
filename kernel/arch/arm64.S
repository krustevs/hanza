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

.balign 2048
vectors:
    .rept 16
    b fatal
    .balign 128
    .endr
fatal:
    mrs x0, esr_el1
    mrs x1, far_el1
    b mmu_fault
