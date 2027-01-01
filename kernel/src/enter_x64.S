#ifdef __x86_64__
// Between Windows' code and the kernel's. In the process of a 32-bit program FS has another base in each (trap_x64.cpp).
#define ALT_STACK 0x80000
#define TOP       0x40

// int pn_save(uint64_t regs[23]), void pn_back(const uint64_t regs[23]): Jump in thread.hpp.
    .text
    .p2align 4
    .global pn_save
    .type pn_save, @function
pn_save:
    movq    %rbx, (%rdi)
    movq    %rbp, 8(%rdi)
    movq    %r12, 16(%rdi)
    movq    %r13, 24(%rdi)
    movq    %r14, 32(%rdi)
    movq    %r15, 40(%rdi)
    leaq    8(%rsp), %rax
    movq    %rax, 48(%rdi)
    movq    (%rsp), %rax
    movq    %rax, 56(%rdi)
    stmxcsr 64(%rdi)
    fnstcw  68(%rdi)
    xorl    %eax, %eax
    ret
    .size pn_save, .-pn_save

    .p2align 4
    .global pn_back
    .type pn_back, @function
pn_back:
    movq    (%rdi), %rbx
    movq    8(%rdi), %rbp
    movq    16(%rdi), %r12
    movq    24(%rdi), %r13
    movq    32(%rdi), %r14
    movq    40(%rdi), %r15
    ldmxcsr 64(%rdi)
    fldcw   68(%rdi)
    movq    48(%rdi), %rsp
    movl    $1, %eax
    jmpq    *56(%rdi)
    .size pn_back, .-pn_back

// From here to pn_signal_end FS may have either.
    .text
    .p2align 4
pn_signal_begin:

// The labels in both are their own: a jump over one of them, to a 5 after it, must not end inside.
// rax = the base of FS; needs 8 bytes at (%rsp) and changes rcx, r11, rdi, rsi
.macro get_fs
    testl   $1, pn_fsgsbase(%rip)
    jz      81f
    rdfsbase %rax
    jmp     82f
81: movl    $0x1003, %edi               // ARCH_GET_FS
    movq    %rsp, %rsi
    movl    $158, %eax                  // arch_prctl
    syscall
    movq    (%rsp), %rax
82:
.endm
// The base of FS = rsi; changes rax, rcx, r11, rdi
.macro set_fs
    testl   $1, pn_fsgsbase(%rip)
    jz      91f
    wrfsbase %rsi
    jmp     92f
// Without WRFSBASE: a 32-bit TEB has a descriptor in the LDT (trap_x64.cpp), whose selector gives FS its base.
91: xorl    %ecx, %ecx
93: cmpl    pn_ldt_count(%rip), %ecx
    jae     95f
    leaq    pn_ldt_base(%rip), %rax
    cmpq    %rsi, (%rax,%rcx,8)
    je      94f
    incl    %ecx
    jmp     93b
94: leal    7(,%rcx,8), %ecx            // in the LDT, ring 3
    movl    %ecx, %fs
    jmp     92f
95: movl    $0x1002, %edi               // ARCH_SET_FS
    movl    $158, %eax
    syscall
92:
.endm

// A signal's handler: the real one is in pn_handlers.
    .global pn_signal_entry
    .type pn_signal_entry, @function
pn_signal_entry:
    movq    168(%rdx), %rax             // where the thread was: uc_mcontext.gregs[REG_RIP]
    leaq    pn_signal_begin(%rip), %rcx
    cmpq    %rcx, %rax
    jb      3f
    leaq    pn_signal_end(%rip), %rcx
    cmpq    %rcx, %rax
    jb      .Lprogram
3:  leaq    __executable_start(%rip), %rcx
    cmpq    %rcx, %rax
    jb      4f
    leaq    etext(%rip), %rcx
    cmpq    %rcx, %rax
    jb      .Lkernel
4:  cmpq    pn_vdso(%rip), %rax
    jb      .Lprogram
    cmpq    pn_vdso+8(%rip), %rax
    jae     .Lprogram
.Lkernel:                               // FS is the kernel's already
    leaq    pn_handlers(%rip), %rax
    jmpq    *(%rax,%rdi,8)

.Lprogram:
    subq    $24, %rsp
    movq    %rdi, %r8
    movq    %rsi, %r9
    movq    %rsp, %r10
    andq    $-ALT_STACK, %r10
    addq    $(ALT_STACK - TOP), %r10
    get_fs
    movq    %rax, 8(%rsp)
    movq    (%r10), %rsi
    cmpq    %rax, %rsi
    je      5f
    movq    %rax, 8(%r10)
    set_fs
5:  movq    %r8, %rdi
    movq    %r9, %rsi
    leaq    pn_handlers(%rip), %rax
    callq   *(%rax,%rdi,8)
    movq    %rsp, %r10
    andq    $-ALT_STACK, %r10
    addq    $(ALT_STACK - TOP), %r10
    movq    8(%rsp), %rsi
    movq    16(%r10), %rcx              // another one that it is to have
    testq   %rcx, %rcx
    cmovneq %rcx, %rsi
    movq    $0, 16(%r10)
    cmpq    (%r10), %rsi
    je      6f
    set_fs
6:  addq    $32, %rsp                   // and the return address: the way back is sigreturn, from here
    movl    $15, %eax
    syscall
    ud2
    .size pn_signal_entry, .-pn_signal_entry

// void pn_segment(void);  Gives this thread's FS the selector of Linux' data segment and leaves its base as it is. 32-bit code cannot
// use a segment without a selector, whatever its base is, and WRFSBASE, with which wow64cpu.dll and set_fs change that, does not give it
// one. (QEMU's own processor does not mind; real ones do.) ARCH_SET_FS would take it away again. Without WRFSBASE set_fs uses the LDT instead.
    .global pn_segment
    .type pn_segment, @function
pn_segment:
    testl   $1, pn_fsgsbase(%rip)
    jz      1f
    rdfsbase %rax
    movl    $0x2B, %ecx
    movl    %ecx, %fs
    wrfsbase %rax
1:  ret
    .size pn_segment, .-pn_segment

// void pn_enter(const uint64_t regs[8]);  rcx, rdx, r8, r9, rbp, rsp, rip, the base of FS or 0
// Loads what Windows' code begins with and jumps to it. The processor's control words are those of a new thread on Windows.
    .global pn_enter
    .type pn_enter, @function
    .p2align 4
pn_enter:
    fninit
    pushq   $0x27F
    fldcw   (%rsp)
    movl    $0x1F80, (%rsp)
    ldmxcsr (%rsp)
    cld
    movq    %rdi, %rdx
    movq    56(%rdi), %rsi
    testq   %rsi, %rsi
    jz      7f
    set_fs
7:  movq    %rdx, %rax
    movq    0(%rax), %rcx
    movq    8(%rax), %rdx
    movq    16(%rax), %r8
    movq    24(%rax), %r9
    movq    32(%rax), %rbp
    movq    40(%rax), %rsp
    movq    48(%rax), %rax
    xorl    %ebx, %ebx
    xorl    %esi, %esi
    xorl    %edi, %edi
    xorl    %r12d, %r12d
    xorl    %r13d, %r13d
    xorl    %r14d, %r14d
    xorl    %r15d, %r15d
    jmpq    *%rax
    .size pn_enter, .-pn_enter
pn_signal_end:

    .section .note.GNU-stack,"",@progbits
#endif
