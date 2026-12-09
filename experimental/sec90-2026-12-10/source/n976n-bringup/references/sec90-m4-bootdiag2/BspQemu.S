/* Exercise the two linked BSP leaf functions at EL1 on QEMU virt.
 * Only the test driver, tables, saved results and fixed test pages belong to the fixture. */
    .text
    msr daifset,#15
    mov x8,#0x80000000
    msr hcr_el2,x8
    mov x8,#0x3c5
    msr spsr_el2,x8
    adr x8,.Lbsp
    msr elr_el2,x8
    isb
    eret
.Lbsp:
    mov x8,#0x43900000
    msr ttbr0_el1,x8
    ldr x8,=0x803519
    msr tcr_el1,x8
    mov x8,#0xff00
    msr mair_el1,x8
    dsb sy
    isb
    tlbi vmalle1
    dsb sy
    isb
    mrs x8,sctlr_el1
    mov x9,#0x1005
    orr x8,x8,x9
    msr sctlr_el1,x8
    isb
    mov x19,#0x43000000
    add x8,x19,#4096
    mov sp,x8
    add x20,x19,#2048
    mov x21,#CASE_COUNT
.Lcase:
    ldp x0,x1,[x20]
    ldp x2,x3,[x20,#16]
    ldr x4,[x20,#32]
    add x5,x20,#40
    bl .Lobserve
    str x0,[x19],#8
    ldp x8,x9,[x20,#48]
    stp x8,x9,[x19],#16
    add x20,x20,#64
    subs x21,x21,#1
    b.ne .Lcase
    // A different pre-existing PAR and DAIF value for each translation.
    mov x0,#0x43000000
    at s1e1w,x0
    isb
    mov x0,#0x40080000
    msr daifclr,#8
    bl .Lpar_case
    mov x0,#0x40080000
    at s1e1w,x0
    isb
    mov x0,#0x43000000
    msr daifset,#8
    bl .Lpar_case
    mov x20,#0x43000000
    mov x21,#0x09000000
.Lword:
    ldr x9,[x20],#8
    mov x10,#16
.Lhex:
    ror x9,x9,#60
    and w11,w9,#15
    add w12,w11,#48
    add w13,w11,#87
    cmp w11,#10
    csel w12,w12,w13,lo
    str w12,[x21]
    subs x10,x10,#1
    b.ne .Lhex
    mov w12,#10
    str w12,[x21]
    cmp x20,x19
    b.ne .Lword
    ldr x8,=0x20026
    stp x8,xzr,[x19]
    mov x0,#0x20
    mov x1,x19
    hlt #0xf000       // QEMU semihost SYS_EXIT_EXTENDED
.Lhold:
    wfe
    b .Lhold
.Lpar_case:
    mov x24,x30
    mrs x8,par_el1
    mrs x9,daif
    stp x8,x9,[x19],#16
    bl .Lpar
    mrs x8,par_el1
    mrs x9,daif
    str x0,[x19],#8
    stp x8,x9,[x19],#16
    br x24
    .balign 16
.Lobserve:
    .incbin "observe.bin"
    .balign 16
.Lpar:
    .incbin "par.bin"
