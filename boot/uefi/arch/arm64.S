.text
.globl enter_kernel
// x0 = boot_info, x1 = new stack top, x2 = entry, [x3, x4) = loaded code.
enter_kernel:
    msr daifset, #0xf

    // Publish freshly written instructions to the point of unification.
    // The image starts on a page boundary. CTR_EL0 gives log2(words/line).
    mrs x5, ctr_el0
    ubfx x6, x5, #16, #4
    mov x7, #4
    lsl x6, x7, x6
    mov x8, x3
1:
    dc cvau, x8
    add x8, x8, x6
    cmp x8, x4
    b.lo 1b
    dsb ish
    and x5, x5, #0xf
    lsl x6, x7, x5
2:
    ic ivau, x3
    add x3, x3, x6
    cmp x3, x4
    b.lo 2b
    dsb ish
    isb

    mov sp, x1
    mov x29, xzr
    mov x30, xzr
    br x2

#ifdef HANZA_APPLE_SMOKE
// The smoke kernel retains these loader pages. No firmware vectors after EBS.
.globl smoke_vectors
smoke_vectors:
    msr daifset, #0xf
    adr x9, smoke_traps
    mrs x10, CurrentEL
    cmp x10, #4
    b.ne 1f
    msr vbar_el1, x9
    b 2f
1:
    cmp x10, #8
    b.ne smoke_stop
    msr vbar_el2, x9
2:
    isb
    ret

.globl smoke_stop
smoke_stop:
    msr daifset, #0xf
1:
    wfi
    b 1b

.p2align 11
smoke_traps:
.rept 16
    b smoke_stop
    .space 124
.endr
#endif
