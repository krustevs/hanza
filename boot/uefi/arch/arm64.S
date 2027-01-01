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
