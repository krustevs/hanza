.text
.globl switch_root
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

// IDT gates point to successive 16-byte entries. Supply a sentinel only
// where the CPU did not push an error code. No external IRQ gates.
.globl exception_stubs
.balign 16
exception_stubs:
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    .if \n == 2 || \n == 8 || \n == 18
    jmp exception_halt             // NMI, double fault and machine check.
    .else
    .if !(\n == 10 || \n == 11 || \n == 12 || \n == 13 || \n == 14 || \
         \n == 17 || \n == 21 || \n == 29 || \n == 30)
    pushq $-1
    .endif
    pushq $\n
    jmp synchronous
    .endif
    .balign 16
    .endr

synchronous:
    // Vector, error, RIP, CS, RFLAGS, RSP, SS. The processor aligned the
    // stack before pushing. Seven words plus 15 GPRs align the SysV call.
    cmpw $8, 24(%rsp)
    jne exception_halt
    cld
    .irp reg,rax,rbx,rcx,rdx,rsi,rdi,rbp,r8,r9,r10,r11,r12,r13,r14,r15
    pushq %\reg
    .endr
    movq %rsp, %rdi
    movq %cr2, %rsi
    call x86_exception
    .irp reg,r15,r14,r13,r12,r11,r10,r9,r8,rbp,rdi,rsi,rdx,rcx,rbx,rax
    popq %\reg
    .endr
    addq $16, %rsp
    iretq

.globl exception_halt, halt_loop
exception_halt:
    cli
halt_loop:
    hlt
    jmp halt_loop

.globl probe_absent, probe_readonly, probe_confirmed
probe_absent:
    movq (%rdi), %rcx
    xorl %eax, %eax
    ret
probe_readonly:
    movq $0, (%rdi)
    xorl %eax, %eax
    ret
probe_confirmed:
    movl $1, %eax
    ret

// Deliberately trap with RSP 8 mod 16 and DF set. The handler must clear
// DF for C, and IRETQ must restore it together with the original RSP.
.globl probe_breakpoint, breakpoint_site, breakpoint_resume
probe_breakpoint:
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    pushq $0x123
    pushq $0x456
    movq %rsp, %rbp
    .set sentinel, 0x100
    .irp reg,rax,rbx,rcx,rdx,rsi,rdi,r8,r9,r10,r11,r12,r13,r14,r15
    movq $sentinel, %\reg
    .set sentinel, sentinel+1
    .endr
    std
    stc
breakpoint_site:
    int3
breakpoint_resume:
    pushfq
    cld
    .set sentinel, 0x100
    .irp reg,rax,rbx,rcx,rdx,rsi,rdi,r8,r9,r10,r11,r12,r13,r14,r15
    cmpq $sentinel, %\reg
    jne failed
    .set sentinel, sentinel+1
    .endr
    popq %rax
    andl $0x601, %eax
    cmpl $0x401, %eax              // DF, CF restored, IF still clear.
    jne bad
    cmpq %rbp, %rsp
    jne bad
    cmpq $0x456, (%rsp)
    jne bad
    cmpq $0x123, 8(%rsp)
    jne bad
    movl $1, %eax
    jmp restore
failed:
    popq %rax
bad:
    xorl %eax, %eax
restore:
    addq $16, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret
