.text
// x0 = outgoing, x1 = incoming. A suspended BL resumes just like a
// normal return. The caller owns volatile registers and condition codes.
.globl context_switch
context_switch:
    mov x9, sp
    stp x9, x30, [x0]
    stp x19, x20, [x0, #16]
    stp x21, x22, [x0, #32]
    stp x23, x24, [x0, #48]
    stp x25, x26, [x0, #64]
    stp x27, x28, [x0, #80]
    str x29, [x0, #96]

    ldp x9, x30, [x1]
    ldp x19, x20, [x1, #16]
    ldp x21, x22, [x1, #32]
    ldp x23, x24, [x1, #48]
    ldp x25, x26, [x1, #64]
    ldp x27, x28, [x1, #80]
    ldr x29, [x1, #96]
    mov sp, x9
    ret

.globl context_start, context_masked
context_start:
    mov x0, x19
    mov x1, x20
    bl context_task
    b exception_halt

context_masked:
    mrs x0, daif
    and x0, x0, #0x3c0
    cmp x0, #0x3c0
    cset w0, eq
    ret

// Test wrapper only. Keep the C caller's registers on this stack, so
// even a bad restored sentinel can be reported safely to C.
.globl context_probe, resume_boot, resume_a, resume_b
context_probe:
    sub sp, sp, #112
    mov x9, sp
    stp x9, x2, [sp]
    stp x19, x20, [sp, #16]
    stp x21, x22, [sp, #32]
    stp x23, x24, [sp, #48]
    stp x25, x26, [sp, #64]
    stp x27, x28, [sp, #80]
    stp x29, x30, [sp, #96]
    .irp n,19,20,21,22,23,24,25,26,27,28,29
    add x\n, x2, #(\n-19)
    .endr
    cbz w2, 1f
    cmp w2, #1
    b.eq 2f
    bl context_switch
resume_b:
    mov w10, #2
    b 3f
1:
    bl context_switch
resume_boot:
    mov w10, #0
    b 3f
2:
    bl context_switch
resume_a:
    mov w10, #1
3:
    ldp x9, x2, [sp]
    cmp sp, x9
    b.ne exception_halt
    mov w0, wzr
    cmp w10, w2
    b.ne 4f
    .irp n,19,20,21,22,23,24,25,26,27,28,29
    cmp x\n, x2
    b.ne 4f
    add x2, x2, #1
    .endr
    mov w0, #1
4:
    ldp x19, x20, [sp, #16]
    ldp x21, x22, [sp, #32]
    ldp x23, x24, [sp, #48]
    ldp x25, x26, [sp, #64]
    ldp x27, x28, [sp, #80]
    ldp x29, x30, [sp, #96]
    add sp, sp, #112
    ret
