.text
// rdi = outgoing, rsi = incoming. Save the post-return RSP and RIP
// separately. Rebuild the return slot only on the destination stack.
.globl context_switch
context_switch:
    popq 8(%rdi)
    movq %rsp, (%rdi)
    movq %rbx, 16(%rdi)
    movq %rbp, 24(%rdi)
    movq %r12, 32(%rdi)
    movq %r13, 40(%rdi)
    movq %r14, 48(%rdi)
    movq %r15, 56(%rdi)

    movq 16(%rsi), %rbx
    movq 24(%rsi), %rbp
    movq 32(%rsi), %r12
    movq 40(%rsi), %r13
    movq 48(%rsi), %r14
    movq 56(%rsi), %r15
    movq (%rsi), %rsp
    pushq 8(%rsi)
    ret

.globl context_start, context_masked
context_start:
    // The initial RSP is 16-byte aligned here, 8 mod 16 at C entry.
    movq %rbx, %rdi
    movq %rbp, %rsi
    xorl %ebp, %ebp
    call context_task
    jmp exception_halt

context_masked:
    pushfq
    popq %rax
    testl $0x600, %eax             // IF and DF both clear.
    sete %al
    ret

// Test wrapper only. Nine pushes leave RSP aligned at each CALL.
.globl context_probe, resume_boot, resume_a, resume_b
context_probe:
    .irp reg,rbx,rbp,r12,r13,r14,r15
    pushq %\reg
    .endr
    pushq $0
    pushq %rdx
    leaq -8(%rsp), %rax
    pushq %rax
    .set slot, 0
    .irp reg,rbx,rbp,r12,r13,r14,r15
    leaq slot(%rdx), %\reg
    .set slot, slot+1
    .endr
    testl %edx, %edx
    jz 1f
    cmpl $1, %edx
    je 2f
    call context_switch
resume_b:
    movl $2, %ecx
    jmp 3f
1:
    call context_switch
resume_boot:
    xorl %ecx, %ecx
    jmp 3f
2:
    call context_switch
resume_a:
    movl $1, %ecx
3:
    cmpq (%rsp), %rsp
    jne exception_halt
    movq 8(%rsp), %rdx
    xorl %eax, %eax
    cmpl %ecx, %edx
    jne 4f
    .irp reg,rbx,rbp,r12,r13,r14,r15
    cmpq %rdx, %\reg
    jne 4f
    incq %rdx
    .endr
    movl $1, %eax
4:
    addq $24, %rsp
    .irp reg,r15,r14,r13,r12,rbp,rbx
    popq %\reg
    .endr
    ret
