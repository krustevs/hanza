.text
.globl switch_root, page_fault, fatal_exception, mmu_absent, mmu_readonly
switch_root:
    lgdt (%rsi)
    lidt (%rdx)
    pushq $8
    leaq 1f(%rip), %rax
    pushq %rax
    lretq
1:
    movw $16, %ax
    movw %ax, %ss
    movw %ax, %ds
    movw %ax, %es
    movq %rdi, %cr3
    ret

// Only a fault at one of these exact instructions can return true.
mmu_absent:
    xorl %eax, %eax
probe_read:
    movq (%rdi), %rcx
    ret
mmu_readonly:
    xorl %eax, %eax
probe_write:
    movq $0, (%rdi)
    ret
confirmed:
    movl $1, %eax
    ret

page_fault:
    movq %cr2, %rax
    cmpq %rdi, %rax
    jne unexpected
    leaq probe_read(%rip), %rax
    cmpq %rax, 8(%rsp)
    jne check_write
    cmpq $0, (%rsp)              // Supervisor read of a non-present page.
    jne unexpected
    jmp recover
check_write:
    leaq probe_write(%rip), %rax
    cmpq %rax, 8(%rsp)
    jne unexpected
    cmpq $3, (%rsp)              // Supervisor write rejected by protection.
    jne unexpected
recover:
    addq $8, %rsp
    leaq confirmed(%rip), %rax
    movq %rax, (%rsp)
    iretq
unexpected:
    movq (%rsp), %rdi
    movq %cr2, %rsi
    jmp fatal
fatal_exception:
    movq $-1, %rdi
    xorl %esi, %esi
fatal:
    andq $-16, %rsp
    call mmu_fault
    ud2
