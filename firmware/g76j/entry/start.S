// SPDX-License-Identifier: MIT
// SEC62: preserved bounded Android entry, cache synchronization and display.
#define MMU_CONSOLE 1
.section .text.boot,"ax"
.global image_start, probe_entry
image_start:
 b probe_entry
 .long 0
 .quad 0x80000
 .quad image_size
 .quad 0x0a
 .quad 0
 .quad 0xecefecef
 .quad 0
 .ascii "ARM\x64"
 .long 0
probe_entry:
 mov x19,x0
 adr x23,image_start
 msr DAIFSet,#15
 mrs x24,CurrentEL
 cmp x24,#4
 b.ne probe_halt
 mrs x25,SCTLR_EL1
 mov x0,#0x1005
 tst x25,x0
 b.ne probe_halt
 b .Lruntime
.section .text,"ax"
.global probe_halt
probe_halt:
 b probe_halt
.macro addr reg,symbol
 adrp \reg,\symbol
 add \reg,\reg,:lo12:\symbol
.endm
.Lruntime:
 tst x23,#0xfff
 b.ne probe_halt
 movz x0,#0x8000,lsl #16
 add x0,x0,#2,lsl #12
 cmp x23,x0
 b.lo probe_halt
 addr x1,image_end
 movz x0,#0x8700,lsl #16
 cmp x1,x0
 b.hi probe_halt
 cmp x1,x23
 b.ls probe_halt
 mov x0,x23
 bl probe_invalidate_data_range
 cbnz x0,probe_halt
 addr x0,__bss_start
 addr x1,__bss_end
1: cmp x0,x1
 b.hs 2f
 str xzr,[x0],#8
 b 1b
2:
 addr x28,probe_stack_top
 msr SPSel,#1
 mov sp,x28
 mov x18,xzr
 addr x0,probe_exception_vectors
 msr VBAR_EL1,x0
 mrs x0,CPACR_EL1
 orr x0,x0,#0x300000
 msr CPACR_EL1,x0
 isb
 movz x0,#0xa55a
 movk x0,#0xa55a,lsl #16
 movk x0,#0xa55a,lsl #32
 movk x0,#0xa55a,lsl #48
 addr x1,probe_stack_guard_low
 stp x0,x0,[x1]
 addr x1,probe_stack_guard_high
 stp x0,x0,[x1]
 bl probe_diag_init
 mov x0,x19
 bl probe_sec_load
 b probe_halt

// Preserved bounded pre-cache invalidation: no stack or external stores.
.global probe_invalidate_data_range
probe_invalidate_data_range:
 cmp x0,x1
 b.hs 9f
 orr x2,x0,x1
 tst x2,#0xfff
 b.ne 9f
 mrs x2,SCTLR_EL1
 mov x3,#0x1005
 tst x2,x3
 b.ne 9f
 mrs x2,CTR_EL0
 ubfx x2,x2,#16,#4
 mov x3,#4
 lsl x3,x3,x2
 cmp x3,#16
 b.lo 9f
 cmp x3,#2048
 b.hi 9f
 dsb sy
1: dc ivac,x0
 add x0,x0,x3
 cmp x0,x1
 b.lo 1b
 dsb sy
 isb
 mov x0,#0
 ret
9: mov x0,#1
 ret

.global probe_sec_sync
probe_sec_sync:
 mov x2,x0
1: dc cvac,x2
 add x2,x2,#4
 cmp x2,x1
 b.lo 1b
 dsb sy
2: ic ivau,x0
 add x0,x0,#4
 cmp x0,x1
 b.lo 2b
 dsb sy
 isb
 ret

#include "sec77_framebuffer.inc"
.balign 2048
.global probe_exception_vectors
probe_exception_vectors:
.rept 16
 b probe_exception
 .space 124
.endr
probe_exception:
 msr DAIFSet,#15
 addr x9,probe_sec49_report
 mov x10,#0x43ee
 str x10,[x9,#128]
 mrs x10,ESR_EL1
 str x10,[x9,#136]
 mrs x10,ELR_EL1
 str x10,[x9,#144]
 mrs x10,FAR_EL1
 str x10,[x9,#152]
 mrs x10,SPSR_EL1
 str x10,[x9,#160]
 mrs x10,CurrentEL
 str x10,[x9,#168]
 mov x0,#2
 mov x1,#0x43ee
 bl probe_sec_screen
 b probe_halt

.section .bss,"aw",%nobits
.balign 16
.global band_child_owns_display
.type band_child_owns_display,%object
band_child_owns_display: .space 56
.section .stack,"aw"
.balign 4096
.space 4080
.global probe_stack_guard_low,probe_stack_bottom,probe_stack_top,probe_stack_guard_high
probe_stack_guard_low: .space 16
probe_stack_bottom: .space 65536
probe_stack_top:
probe_stack_guard_high: .space 16
.balign 4096

// Preserve typed symbols for the existing retained-relocation ELF auditor.
.type image_start,%object
.type image_end,%object
.type image_size,%object
.type wrapper_code_end,%object
.type __writable_start,%object
.type __writable_end,%object
.type __data_start,%object
.type __data_end,%object
.type __bss_start,%object
.type __bss_end,%object
.type probe_stack_bottom,%object
.type probe_stack_top,%object
.type probe_stack_guard_low,%object
.type probe_stack_guard_high,%object
.type probe_entry,%function
.type probe_halt,%function
.type probe_sec_screen,%function
.type probe_sec_sync,%function
.type probe_invalidate_data_range,%function
