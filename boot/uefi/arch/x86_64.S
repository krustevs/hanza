.text
.globl enter_kernel
// Microsoft x64 (rcx, rdx, r8) -> System V (rdi) on the new 16-byte-aligned stack.
enter_kernel:
    cli
    cld
    movq %rcx, %rdi
    movq %rdx, %rsp
    xorl %ebp, %ebp
    callq *%r8
    ud2
