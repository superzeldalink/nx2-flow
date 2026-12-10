// Lazy memory's way in from a fault (lazy.c has the story). fault_entry.s branches here first, with x0 the kind of fault and x1 where
// the kernel left the thread's registers (x0 to x8, then the link register 0x48, the stack pointer 0x50, the program counter 0x58,
// the state 0x60, two auxiliary words, the fault's class 0x6c, the address touched 0x70).
//
// A data abort from the game's level, of the "translation" kind (nothing mapped there), at an address inside the lazy heap as the
// game has it: nx2_lazy_fault (lazy.c) maps the chunk, and ReturnFromException(0) resumes the thread at the same instruction. The
// kernel gives it back x0 to x8, the link register, the stack pointer, the program counter and the state from its record, and every
// other register as they are at the ReturnFromException: so x9 to x30 and every vector register are kept here around the C code
// (a system call's return clears x8 to x17, Ounce2NX's self-test found, and the C code may use any vector register). It runs on a
// stack of its own: the kernel lets one thread at a time into a fault's handler.
// Anything else goes on to fault_entry.s's log, with x0, x1, x9 to x30 and the stack pointer as the kernel left them.
    .set F_ESR, 0x6c
    .set F_FAR, 0x70
    .set L_ON, 0x00
    .set L_BASE, 0x08
    .set L_LIMIT, 0x10
    .set SAVE, 0x2e0  // x0, x1, the old stack pointer, x9 to x30 (0xd0), q0 to q31 (0x200), fpcr and fpsr (0x10)

    .section .text.nx2_lazy_entry, "ax", %progbits
    .balign 4
    .global nx2_lazy_entry
    .type nx2_lazy_entry, %function
nx2_lazy_entry:
    cbz x1, 90f
    adrp x2, nx2_lazy
    add x2, x2, :lo12:nx2_lazy
    ldr w3, [x2, #L_ON]
    cbz w3, 90f
    ldr w3, [x1, #F_ESR]
    lsr w4, w3, #26
    cmp w4, #0x24               // a data abort from a lower level
    b.ne 90f
    and w4, w3, #0x3c
    cmp w4, #0x04               // a translation fault, at any level of the tables
    b.ne 90f
    ldr x4, [x1, #F_FAR]
    ldr x5, [x2, #L_BASE]
    ldr x6, [x2, #L_LIMIT]
    sub x7, x4, x5
    cmp x7, x6
    b.hs 90f                    // outside [base, base + limit)

    adrp x5, nx2_lazy_stack_top
    add x5, x5, :lo12:nx2_lazy_stack_top
    mov x6, sp
    mov sp, x5
    sub sp, sp, #SAVE
    stp x0, x1, [sp, #0x00]
    stp x6, x9, [sp, #0x10]
    stp x10, x11, [sp, #0x20]
    stp x12, x13, [sp, #0x30]
    stp x14, x15, [sp, #0x40]
    stp x16, x17, [sp, #0x50]
    stp x18, x19, [sp, #0x60]
    stp x20, x21, [sp, #0x70]
    stp x22, x23, [sp, #0x80]
    stp x24, x25, [sp, #0x90]
    stp x26, x27, [sp, #0xa0]
    stp x28, x29, [sp, #0xb0]
    str x30, [sp, #0xc0]
    add x2, sp, #0xd0
    stp q0, q1, [x2, #0x000]
    stp q2, q3, [x2, #0x020]
    stp q4, q5, [x2, #0x040]
    stp q6, q7, [x2, #0x060]
    stp q8, q9, [x2, #0x080]
    stp q10, q11, [x2, #0x0a0]
    stp q12, q13, [x2, #0x0c0]
    stp q14, q15, [x2, #0x0e0]
    stp q16, q17, [x2, #0x100]
    stp q18, q19, [x2, #0x120]
    stp q20, q21, [x2, #0x140]
    stp q22, q23, [x2, #0x160]
    stp q24, q25, [x2, #0x180]
    stp q26, q27, [x2, #0x1a0]
    stp q28, q29, [x2, #0x1c0]
    stp q30, q31, [x2, #0x1e0]
    mrs x3, fpcr
    mrs x5, fpsr
    add x2, x2, #0x200
    stp x3, x5, [x2]
    sub x2, x2, #0x200
    mov x29, #0                 // (the C code's chain of frames ends here)
    mov x0, x4
    bl nx2_lazy_fault
    mov w8, w0
    add x2, sp, #0xd0
    add x2, x2, #0x200
    ldp x3, x5, [x2]
    sub x2, x2, #0x200
    msr fpcr, x3
    msr fpsr, x5
    ldp q0, q1, [x2, #0x000]
    ldp q2, q3, [x2, #0x020]
    ldp q4, q5, [x2, #0x040]
    ldp q6, q7, [x2, #0x060]
    ldp q8, q9, [x2, #0x080]
    ldp q10, q11, [x2, #0x0a0]
    ldp q12, q13, [x2, #0x0c0]
    ldp q14, q15, [x2, #0x0e0]
    ldp q16, q17, [x2, #0x100]
    ldp q18, q19, [x2, #0x120]
    ldp q20, q21, [x2, #0x140]
    ldp q22, q23, [x2, #0x160]
    ldp q24, q25, [x2, #0x180]
    ldp q26, q27, [x2, #0x1a0]
    ldp q28, q29, [x2, #0x1c0]
    ldp q30, q31, [x2, #0x1e0]
    ldp x6, x9, [sp, #0x10]
    ldp x10, x11, [sp, #0x20]
    ldp x12, x13, [sp, #0x30]
    ldp x14, x15, [sp, #0x40]
    ldp x16, x17, [sp, #0x50]
    ldp x18, x19, [sp, #0x60]
    ldp x20, x21, [sp, #0x70]
    ldp x22, x23, [sp, #0x80]
    ldp x24, x25, [sp, #0x90]
    ldp x26, x27, [sp, #0xa0]
    ldp x28, x29, [sp, #0xb0]
    ldr x30, [sp, #0xc0]
    ldp x0, x1, [sp, #0x00]
    mov sp, x6
    cbz w8, 90f                 // not resumed: a fault after all
    mov w0, #0
    svc #0x28                   // ReturnFromException(0): the thread goes on where it was (straight to the kernel: the host
    brk #0                      // library's svcReturnFromException is wrapped to say an end, hostend.c)
90: b nx2_fault_entry_logged

    .section .bss.nx2_lazy_stack, "aw", %nobits
    .balign 16
nx2_lazy_stack:
    .space 0x4000
nx2_lazy_stack_top:

// The self-test's fault (lazy.c): x0 an address of the lazy heap not mapped yet, x1 where to write what came back. Every register it
// may set is given a value it knows (x_n = 0xa500 + n, but x18; q_n = 0x5100 + n in both halves; the flags Z and C), a store to x0
// faults, and once resumed every register is written out: dump[n] = x_n, dump[31] = the flags, dump[32 + 2n] and [33 + 2n] = q_n.
    .section .text.nx2_lazy_test_regs, "ax", %progbits
    .balign 4
    .global nx2_lazy_test_regs
    .type nx2_lazy_test_regs, %function
nx2_lazy_test_regs:
    stp x29, x30, [sp, #-0xa0]!
    mov x29, sp
    stp x19, x20, [sp, #0x10]
    stp x21, x22, [sp, #0x20]
    stp x23, x24, [sp, #0x30]
    stp x25, x26, [sp, #0x40]
    stp x27, x28, [sp, #0x50]
    stp d8, d9, [sp, #0x60]
    stp d10, d11, [sp, #0x70]
    stp d12, d13, [sp, #0x80]
    stp d14, d15, [sp, #0x90]
    .irp n, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    mov x2, #(0x5100 + \n)
    dup v\n\().2d, x2
    .endr
    mov x2, #0x60000000
    msr nzcv, x2
    .irp n, 2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,19,20,21,22,23,24,25,26,27,28
    mov x\n, #(0xa500 + \n)
    .endr
    str x2, [x0]                // the fault
    .irp n, 2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,19,20,21,22,23,24,25,26,27,28
    str x\n, [x1, #(8 * \n)]
    .endr
    mrs x2, nzcv
    str x2, [x1, #0xf8]
    .irp n, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    str q\n, [x1, #(0x100 + 16 * \n)]
    .endr
    ldp d8, d9, [sp, #0x60]
    ldp d10, d11, [sp, #0x70]
    ldp d12, d13, [sp, #0x80]
    ldp d14, d15, [sp, #0x90]
    ldp x19, x20, [sp, #0x10]
    ldp x21, x22, [sp, #0x20]
    ldp x23, x24, [sp, #0x30]
    ldp x25, x26, [sp, #0x40]
    ldp x27, x28, [sp, #0x50]
    ldp x29, x30, [sp], #0xa0
    ret
