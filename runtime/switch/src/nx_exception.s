// User-mode exception entry, in place of libnx's. The kernel enters it on the faulting
// thread with x0 = kind and x1 = ThreadExceptionFrameA64 (x0-x8, lr, sp, pc, pstate, afsr0,
// afsr1, esr, far). The other registers still belong to the interrupted code.
//
// nx_exception_filter either makes the page available, and the access is repeated, or
// points the frame at the crash report. One thread at a time uses the stack here.
.section .text.__libnx_exception_entry, "ax", %progbits
.global __libnx_exception_entry
.type __libnx_exception_entry, %function
.align 2
__libnx_exception_entry:
    cbz  x1, .Labort
    adrp x2, nx_exception_lock
    add  x2, x2, #:lo12:nx_exception_lock
    mov  w3, #1
1:  ldaxr w4, [x2]
    cbnz w4, 2f
    stxr w4, w3, [x2]
    cbnz w4, 1b
    b    3f
2:  yield
    b    1b
3:  mov  x5, sp
    adrp x6, nx_exception_stack_top
    add  x6, x6, #:lo12:nx_exception_stack_top
    mov  sp, x6
    sub  sp, sp, #0x2B0
    str  x5, [sp, #0x00]
    stp  x9,  x10, [sp, #0x10]
    stp  x11, x12, [sp, #0x20]
    stp  x13, x14, [sp, #0x30]
    stp  x15, x16, [sp, #0x40]
    stp  x17, x18, [sp, #0x50]
    stp  x19, x20, [sp, #0x60]
    stp  x21, x22, [sp, #0x70]
    stp  x23, x24, [sp, #0x80]
    stp  x25, x26, [sp, #0x90]
    stp  x27, x28, [sp, #0xA0]
    str  x29,      [sp, #0x08]
    stp  q0,  q1,  [sp, #0xB0]
    stp  q2,  q3,  [sp, #0xD0]
    stp  q4,  q5,  [sp, #0xF0]
    stp  q6,  q7,  [sp, #0x110]
    stp  q8,  q9,  [sp, #0x130]
    stp  q10, q11, [sp, #0x150]
    stp  q12, q13, [sp, #0x170]
    stp  q14, q15, [sp, #0x190]
    stp  q16, q17, [sp, #0x1B0]
    stp  q18, q19, [sp, #0x1D0]
    stp  q20, q21, [sp, #0x1F0]
    stp  q22, q23, [sp, #0x210]
    stp  q24, q25, [sp, #0x230]
    stp  q26, q27, [sp, #0x250]
    stp  q28, q29, [sp, #0x270]
    stp  q30, q31, [sp, #0x290]
    mrs  x19, fpcr
    mrs  x20, fpsr
    add  x2, sp, #0x10
    ldr  x3, [sp, #0x08]
    bl   nx_exception_filter          // (kind, frame, x9..x28, fp)
    msr  fpcr, x19
    msr  fpsr, x20
    ldp  q0,  q1,  [sp, #0xB0]
    ldp  q2,  q3,  [sp, #0xD0]
    ldp  q4,  q5,  [sp, #0xF0]
    ldp  q6,  q7,  [sp, #0x110]
    ldp  q8,  q9,  [sp, #0x130]
    ldp  q10, q11, [sp, #0x150]
    ldp  q12, q13, [sp, #0x170]
    ldp  q14, q15, [sp, #0x190]
    ldp  q16, q17, [sp, #0x1B0]
    ldp  q18, q19, [sp, #0x1D0]
    ldp  q20, q21, [sp, #0x1F0]
    ldp  q22, q23, [sp, #0x210]
    ldp  q24, q25, [sp, #0x230]
    ldp  q26, q27, [sp, #0x250]
    ldp  q28, q29, [sp, #0x270]
    ldp  q30, q31, [sp, #0x290]
    ldp  x9,  x10, [sp, #0x10]
    ldp  x11, x12, [sp, #0x20]
    ldp  x13, x14, [sp, #0x30]
    ldp  x15, x16, [sp, #0x40]
    ldp  x17, x18, [sp, #0x50]
    ldp  x19, x20, [sp, #0x60]
    ldp  x21, x22, [sp, #0x70]
    ldp  x23, x24, [sp, #0x80]
    ldp  x25, x26, [sp, #0x90]
    ldp  x27, x28, [sp, #0xA0]
    ldr  x29,      [sp, #0x08]
    ldr  x5, [sp, #0x00]
    mov  sp, x5
    adrp x2, nx_exception_lock
    add  x2, x2, #:lo12:nx_exception_lock
    stlr wzr, [x2]
    mov  w0, wzr
    svc  0x28                         // ReturnFromException
.Labort:
    mov  w0, #0xf801
    svc  0x28
    b    .

.section .bss.nx_exception_stack, "aw", %nobits
.align 4
nx_exception_stack:
    .space 0x8000
nx_exception_stack_top:
.align 2
nx_exception_lock:
    .space 4
