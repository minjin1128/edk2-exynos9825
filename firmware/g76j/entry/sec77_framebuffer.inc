// SPDX-License-Identifier: MIT
// Thin lower-screen status strip. The admitted entry has initialized SP_EL1,
// the stack guards, and VBAR. Preserve the bootloader DTB in x19 across draw.
.global probe_diag_init
.type probe_diag_init,%function
probe_diag_init:
    stp x29,x30,[sp,#-16]!
    mov x0,#70
    mov x1,#1
    bl probe_sec_screen
    dsb sy
    movz x0,#0x1903,lsl #16
    mov w1,#0x1281
    str w1,[x0,#0x70]
    dsb sy
    ldp x29,x30,[sp],#16
    ret

.global probe_sec_screen
.type probe_sec_screen,%function
probe_sec_screen:
    addr x15,band_child_owns_display
    cmp x0,#68
    b.eq .Llock
    cmp x0,#69
    b.eq .Lunlock
    ldar x14,[x15]
    cbnz x14,.Lreturn
    // SEC publishes failure fields before its terminal Event 2. Save only
    // the two meaningful fields, and only in their identified record type.
    cmp x0,#1
    b.eq .Lclassic_sec
    cmp x0,#71
    b.eq .Lwifi_event
    cmp x0,#33
    b.eq .Lheader
    cmp x0,#36
    b.eq .Lfirst
    cmp x0,#38
    b.eq .Lreason
    cmp x0,#64
    b.eq .Lcommit
    cmp x0,#70
    b.eq .Lstage
    cmp x0,#65
    b.eq .Lactivity
    cmp x0,#66
    b.eq .Lap
    cmp x0,#67
    b.eq .Lstop
    cmp x0,#2            // Early loader / PhoneSec terminal error
    b.ne .Lreturn
    cbz x1,.Lreturn
    ldr x13,[x15,#32]
    cmp x13,#3
    b.ne .Lstop
    ldr x14,[x15,#48]
    cmp x1,x14
    b.eq .Lreturn                // Terminal diagnostic already painted.
    b .Lstop
.Llock:
    cbnz x1,.Lreturn
    mov x14,#1
    stlr x14,[x15]
    ret
.Lunlock:
    cbnz x1,.Lreturn
    stlr xzr,[x15]
    ret
.Lheader:
    cmp x1,#0x76
    mov x14,#0x4376
    b.eq .Lrecord
    mov x14,#0x9003
    cmp x1,x14
    b.ne .Lreturn
.Lrecord:
    str x14,[x15,#8]
    stp xzr,xzr,[x15,#16]
    ret
.Lfirst:
    mov x14,#0x4376
    b .Ldetail
.Lreason:
    mov x14,#0x9003
.Ldetail:
    ldr x13,[x15,#8]
    cmp x13,x14
    b.ne .Lreturn
    str x1,[x15,#16]
    mov x13,#1
    str x13,[x15,#24]
    ret
.Lcommit:
    ldr x13,[x15,#24]
    cmp x13,#1
    b.ne .Lreturn
    mov x13,#2
    str x13,[x15,#24]
    ret
.Lstop:
    // White backed, fixed size STOP + 16 hexadecimal digits (1104 x 40).
    stp x19,x30,[sp,#-16]!
    mov x19,x1
    mov w7,#1104
    mov w8,#40
    mov w9,#-1
    bl .Lrect
    adr x0,.Lstop_text
    mov w1,#188
    mov w2,#406          // native y=2454
    bl probe_diag_text
    mov x0,x19
    mov w1,#310
    mov w2,#406
    bl probe_diag_hex64
    addr x15,band_child_owns_display
    ldr x13,[x15,#8]
    ldr x14,[x15,#24]
    cmp x13,x19
    b.ne .Lstop_publish
    cmp x14,#2
    b.ne .Lstop_publish
    ldr x19,[x15,#16]
    adr x0,.Ldetail_text
    mov w1,#730
    mov w2,#406
    bl probe_diag_text
    mov x0,x19
    mov w1,#790
    mov w2,#406
    bl probe_diag_hex64
.Lstop_publish:
    mov w7,#1104
    mov w8,#40
    bl .Lpublish
    ldp x19,x30,[sp],#16
    ret
// Event 70 arrives once per real software boundary, or immediately after a
// firmware-owned GOP clear. Events 65 and 66 are already bounded at source.
.Lclassic_sec:
    ldr x13,[x15,#32]
    cmp x1,#1
    b.ne .Lclassic_dxe
    cmp x13,#2                 // EFI LOADER armed this exact transition.
    b.ne .Lreturn
    mov x1,#3
    str x1,[x15,#32]
    b .Lstage_label
.Lclassic_dxe:
    cmp x1,#4
    b.ne .Lreturn
    cmp x13,#3
    b.ne .Lreturn
    str xzr,[x15,#32]
    mov x1,#10
    b .Lstage_label
.Lstage:
    cmp x1,#2
    b.ne .Lclassic_console
    str x1,[x15,#32]
    b .Lstage_label
.Lclassic_console:
    cmp x1,#4
    b.ne .Lstage_label
    str xzr,[x15,#32]          // BDS starts. Its Event 1 is never a SEC stage.
.Lstage_label:
    cbz x1,.Lreturn
    cmp x1,#11
    b.hi .Lreturn
    sub x1,x1,#1
    adr x2,.Lstage_labels
    ldrsw x3,[x2,x1,lsl #2]
    add x0,x2,x3
    b .Ldraw_label
.Lap:
    cbz x1,.Lreturn
    cmp x1,#3
    b.hi .Lreturn
    adr x0,.Lap_label
    b .Ldraw_count
.Lactivity:
    lsr x1,x1,#10    // Complete validated KiB, never a wrapped phase or percent.
    adr x0,.Lread_label
.Ldraw_count:
    stp x19,x30,[sp,#-48]!
    mov x19,x0
    add x4,sp,#48
    strb wzr,[x4,#-1]!
    mov x5,#10
.Ldigit:
    udiv x6,x1,x5
    msub x7,x6,x5,x1
    add w7,w7,#48
    strb w7,[x4,#-1]!
    mov x1,x6
    cbnz x1,.Ldigit
    str x4,[sp,#16]
    bl .Lbackground
    mov x0,x19
    mov w1,#188
    mov w2,#406
    bl probe_diag_text
    ldr x0,[sp,#16]
    mov w2,#406
    bl probe_diag_text   // w1 is the next column after the label.
    bl .Lpublish_full
    ldp x19,x30,[sp],#48
    ret
.Ldraw_label:
    stp x19,x30,[sp,#-16]!
    mov x19,x0
    bl .Lbackground
    mov x0,x19
    mov w1,#188
    mov w2,#406
    bl probe_diag_text
    bl .Lpublish_full
    ldp x19,x30,[sp],#16
    ret
.Lbackground:
    mov w7,#1104
    mov w8,#40
    mov w9,#-1
    b .Lrect
.Lpublish_full:
    mov w7,#1104
    mov w8,#40
    b .Lpublish
.Lreturn:
    ret

// Native 1440x3040, pitch 5760. Rect origin x168,y2448. All callers bound sizes.
.macro origin reg
    movz \reg,#((0xca000000+2448*5760+168*4)&0xffff)
    movk \reg,#((0xca000000+2448*5760+168*4)>>16),lsl #16
.endm
.Lrect:
    origin x10
    mov w11,#5760
.Lrect_row:
    mov x12,x10
    mov w13,w7
.Lpixel:
    str w9,[x12],#4
    subs w13,w13,#1
    b.ne .Lpixel
    add x10,x10,x11
    subs w8,w8,#1
    b.ne .Lrect_row
    ret
.Lpublish:
    dsb sy
    mrs x14,SCTLR_EL1
    tbnz x14,#0,.Lreturn   // WIN1 maps framebuffer as Device
    tbz x14,#2,.Lreturn
    origin x10
    mov w11,#5760
.Lclean_row:
    mov x12,x10
    mov w13,w7
.Lclean:
    dc cvac,x12
    add x12,x12,#16    // x168, pitch and width are 16-byte aligned.
    subs w13,w13,#4     // Smallest admitted data cache line is 16 bytes.
    b.ne .Lclean
    add x10,x10,x11
    subs w8,w8,#1
    b.ne .Lclean_row
    dsb sy
    ret
// Event 71, already inside the admitted Classic SEC stage and display lock.
// bank:8 | operation:8 | auxiliary:16 | detail:32. Two private words keep
// the previous checkpoint on screen if PhoneSec subsequently calls Stop().
.Lwifi_event:
    ldr x13,[x15,#32]
    cmp x13,#3
    b.ne .Lreturn
    lsr x13,x1,#56
    cmp x13,#2
    b.hi .Lreturn
    ubfx x14,x1,#48,#8
    cbz x14,.Lreturn
    cbnz x13,.Lwifi_pass
    cmp x14,#0x7f
    b.eq .Lwifi_terminal
    cmp x14,#16
    b.hi .Lreturn
    adr x4,.Lwifi_sec_ops
    b .Lwifi_resolve
.Lwifi_pass:
    cmp x14,#44
    b.hi .Lreturn
    adr x4,.Lwifi_pass_ops
.Lwifi_resolve:
    ldrsw x5,[x4,x14,lsl #2]
    cbz x5,.Lreturn
    add x4,x4,x5
    str x1,[x15,#40]
    str xzr,[x15,#48]
    mov x2,xzr
    b .Lwifi_draw
.Lwifi_terminal:
    // The independent producer's SEC STOP carries the full 32-bit reason.
    // Only the four digit reasons shown here can suppress a matching classic
    // Event 2. Other terminal values retain the classic full-width rendering.
    mov w2,w1
    cbz x2,.Lreturn
    cmp x2,#0x10,lsl #12
    b.hs .Lreturn
    ldr x1,[x15,#40]
    cbz x1,.Lwifi_stop_only
    str x2,[x15,#48]
    ubfx x14,x1,#48,#8
    lsr x13,x1,#56
    adr x4,.Lwifi_sec_ops
    adr x5,.Lwifi_pass_ops
    cmp x13,#0
    csel x4,x4,x5,eq
    ldrsw x5,[x4,x14,lsl #2]
    add x4,x4,x5
    b .Lwifi_draw
.Lwifi_stop_only:
    mov x1,x2
    b .Lstop
.Lwifi_draw:
    // x1=last record, x2=optional terminal reason, x4=validated label.
    stp x19,x20,[sp,#-32]!
    stp x21,x30,[sp,#16]
    mov x19,x1
    mov x20,x2
    mov x21,x4
    bl .Lbackground
    lsr x3,x19,#56
    adr x0,.Lwifi_bank_sec
    cbz x3,.Lwifi_prefix
    adr x0,.Lwifi_bank_first
    cmp x3,#1
    b.eq .Lwifi_prefix
    adr x0,.Lwifi_bank_second
.Lwifi_prefix:
    mov w1,#188
    mov w2,#406
    bl probe_diag_text
    mov x0,x21
    mov w2,#406
    bl probe_diag_text
    cbz x20,.Lwifi_fields
    // Touch (4376) and ACPM (9003) can supply a committed 64-bit
    // first-failure record. Keep all its bits alongside the stage and STOP.
    addr x5,band_child_owns_display
    ldr x6,[x5,#8]
    cmp x6,x20
    b.ne .Lwifi_fields
    ldr x6,[x5,#24]
    cmp x6,#2
    b.ne .Lwifi_fields
    adr x0,.Lwifi_data
    mov w1,#596
    mov w2,#406
    bl probe_diag_text
    addr x5,band_child_owns_display
    ldr x0,[x5,#16]
    mov w2,#406
    bl probe_diag_hex64
    b .Lwifi_show_stop
.Lwifi_fields:
    adr x0,.Lwifi_aux
    mov w1,#644
    mov w2,#406
    bl probe_diag_text
    ubfx x0,x19,#32,#16
    mov w2,#406
    mov w3,#12
    bl .Lwifi_hex
    adr x0,.Lwifi_data
    mov w1,#788
    mov w2,#406
    bl probe_diag_text
    mov w0,w19
    mov w2,#406
    mov w3,#28
    bl .Lwifi_hex
    cbz x20,.Lwifi_publish
.Lwifi_show_stop:
    adr x0,.Lwifi_stop
    mov w1,#1028
    mov w2,#406
    bl probe_diag_text
    mov x0,x20
    mov w2,#406
    mov w3,#12
    bl .Lwifi_hex
.Lwifi_publish:
    bl .Lpublish_full
    ldp x21,x30,[sp,#16]
    ldp x19,x20,[sp],#32
    ret
.Lwifi_hex:
    // Use the established glyph leaf, cache treatment and framebuffer bounds.
    mov x17,x30
    mov x16,x0
    mov w15,w1
    mov w14,w2
    mov w13,w3
    b .Ldiag_hex_next
.Lwifi_bank_sec:    .asciz "SEC "
.Lwifi_bank_first:  .asciz "WIFI1 "
.Lwifi_bank_second: .asciz "WIFI2 "
.Lwifi_aux:         .asciz "A"
.Lwifi_data:        .asciz "D"
.Lwifi_stop:        .asciz "STOP"
.balign 4
.balign 4
.Lwifi_sec_ops:
    .long 0
    .long .Lwifi_sec_ops_1 - .Lwifi_sec_ops
    .long .Lwifi_sec_ops_2 - .Lwifi_sec_ops
    .long .Lwifi_sec_ops_3 - .Lwifi_sec_ops
    .long .Lwifi_sec_ops_4 - .Lwifi_sec_ops
    .long .Lwifi_sec_ops_5 - .Lwifi_sec_ops
    .long .Lwifi_sec_ops_6 - .Lwifi_sec_ops
    .long .Lwifi_sec_ops_7 - .Lwifi_sec_ops
    .long .Lwifi_sec_ops_8 - .Lwifi_sec_ops
    .long .Lwifi_sec_ops_9 - .Lwifi_sec_ops
    .long .Lwifi_sec_ops_10 - .Lwifi_sec_ops
    .long .Lwifi_sec_ops_11 - .Lwifi_sec_ops
    .long .Lwifi_sec_ops_12 - .Lwifi_sec_ops
    .long .Lwifi_sec_ops_13 - .Lwifi_sec_ops
    .long .Lwifi_sec_ops_14 - .Lwifi_sec_ops
    .long .Lwifi_sec_ops_15 - .Lwifi_sec_ops
    .long .Lwifi_sec_ops_16 - .Lwifi_sec_ops
.Lwifi_sec_ops_1: .asciz "SEC IMAGE"
.Lwifi_sec_ops_2: .asciz "DT MEMORY"
.Lwifi_sec_ops_3: .asciz "ADMIT"
.Lwifi_sec_ops_4: .asciz "TOUCH ACPM"
.Lwifi_sec_ops_5: .asciz "A55"
.Lwifi_sec_ops_6: .asciz "DISPLAY"
.Lwifi_sec_ops_7: .asciz "WIFI ENTER"
.Lwifi_sec_ops_8: .asciz "WIFI RETURN"
.Lwifi_sec_ops_9: .asciz "INVALIDATE"
.Lwifi_sec_ops_10: .asciz "BUILD HOB"
.Lwifi_sec_ops_11: .asciz "WIFI HOB"
.Lwifi_sec_ops_12: .asciz "WIFI MAP"
.Lwifi_sec_ops_13: .asciz "ENABLE MMU"
.Lwifi_sec_ops_14: .asciz "SEC PERMS"
.Lwifi_sec_ops_15: .asciz "LOAD CORE"
.Lwifi_sec_ops_16: .asciz "CORE ENTRY"
.balign 4
.Lwifi_pass_ops:
    .long 0
    .long .Lwifi_pass_ops_1 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_2 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_3 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_4 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_5 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_6 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_7 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_8 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_9 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_10 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_11 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_12 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_13 - .Lwifi_pass_ops
    .long 0
    .long 0
    .long .Lwifi_pass_ops_16 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_17 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_18 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_19 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_20 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_21 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_22 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_23 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_24 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_25 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_26 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_27 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_28 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_29 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_30 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_31 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_32 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_33 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_34 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_35 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_36 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_37 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_38 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_39 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_40 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_41 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_42 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_43 - .Lwifi_pass_ops
    .long .Lwifi_pass_ops_44 - .Lwifi_pass_ops
.Lwifi_pass_ops_1: .asciz "BOARD"
.Lwifi_pass_ops_2: .asciz "PINS"
.Lwifi_pass_ops_3: .asciz "CLOCKS"
.Lwifi_pass_ops_4: .asciz "PHY"
.Lwifi_pass_ops_5: .asciz "ROOT"
.Lwifi_pass_ops_6: .asciz "TRAIN"
.Lwifi_pass_ops_7: .asciz "CFG"
.Lwifi_pass_ops_8: .asciz "IDENTIFY"
.Lwifi_pass_ops_9: .asciz "CLEANUP"
.Lwifi_pass_ops_10: .asciz "SYS INIT"
.Lwifi_pass_ops_11: .asciz "SYS MUX"
.Lwifi_pass_ops_12: .asciz "SYS LANE"
.Lwifi_pass_ops_13: .asciz "SYS SAMPLE"
.Lwifi_pass_ops_16: .asciz "BAR GUARDS"
.Lwifi_pass_ops_17: .asciz "SIZE BAR0"
.Lwifi_pass_ops_18: .asciz "SIZE BAR2"
.Lwifi_pass_ops_19: .asciz "BAR ASSIGN"
.Lwifi_pass_ops_20: .asciz "MEM ROUTE"
.Lwifi_pass_ops_21: .asciz "MEM DECODE"
.Lwifi_pass_ops_22: .asciz "BAR READ"
.Lwifi_pass_ops_23: .asciz "READ DONE"
.Lwifi_pass_ops_24: .asciz "UNDO DECODE"
.Lwifi_pass_ops_25: .asciz "UNDO BARS"
.Lwifi_pass_ops_26: .asciz "UNDO ROUTE"
.Lwifi_pass_ops_27: .asciz "PORT RETIRE"
.Lwifi_pass_ops_28: .asciz "PASS END"
.Lwifi_pass_ops_29: .asciz "SETTLE"
.Lwifi_pass_ops_30: .asciz "RECHECK"
.Lwifi_pass_ops_31: .asciz "CFG RESTORE"
.Lwifi_pass_ops_32: .asciz "PORT EXPORT"
.Lwifi_pass_ops_33: .asciz "LEASE READY"
.Lwifi_pass_ops_34: .asciz "LINK IDLE"
.Lwifi_pass_ops_35: .asciz "PORT COLD"
.Lwifi_pass_ops_36: .asciz "LEASE CHECK"
.Lwifi_pass_ops_37: .asciz "PCS IDLE"
.Lwifi_pass_ops_38: .asciz "DBI CMD"
.Lwifi_pass_ops_39: .asciz "DBI SELECT"
.Lwifi_pass_ops_40: .asciz "ATU SCAN"
.Lwifi_pass_ops_41: .asciz "ATU CHECK"
.Lwifi_pass_ops_42: .asciz "CORE RESET"
.Lwifi_pass_ops_43: .asciz "CORE RELEASE"
.Lwifi_pass_ops_44: .asciz "CLEAN RESET"
.balign 4
.Lstop_text: .asciz "STOP"
.Ldetail_text: .asciz "D"
.balign 4

.Lstage_labels:
    .long .Lstage_1 - .Lstage_labels
    .long .Lstage_2 - .Lstage_labels
    .long .Lstage_3 - .Lstage_labels
    .long .Lstage_4 - .Lstage_labels
    .long .Lstage_5 - .Lstage_labels
    .long .Lstage_6 - .Lstage_labels
    .long .Lstage_7 - .Lstage_labels
    .long .Lstage_8 - .Lstage_labels
    .long .Lstage_9 - .Lstage_labels
    .long .Lstage_10 - .Lstage_labels
    .long .Lstage_11 - .Lstage_labels
.Lstage_1: .asciz "UEFI ENTRY"
.Lstage_2: .asciz "EFI LOADER"
.Lstage_3: .asciz "SEC"
.Lstage_4: .asciz "CONSOLE"
.Lstage_5: .asciz "A55 CHECK"
.Lstage_6: .asciz "UFS INIT"
.Lstage_7: .asciz "READ SYSTEM"
.Lstage_8: .asciz "LOAD WINDOWS"
.Lstage_9: .asciz "WINDOWS HANDOFF"
.Lstage_10: .asciz "DXE"
.Lstage_11: .asciz "PLATFORM PREP"
.Lap_label: .asciz "A55 CPU "
.Lread_label: .asciz "READ SYSTEM KIB "
.balign 4

probe_diag_text:
.Ldiag_text:
    mov     x17, x30
    mov     x16, x0
    mov     w15, w1
    mov     w14, w2
.Ldiag_text_next:
    ldrb    w0, [x16], #1
    cbz     w0, .Ldiag_text_return
    mov     w1, w15
    mov     w2, w14
    bl      .Ldiag_glyph
    add     w15, w15, #24          // Five scaled columns + one scaled spacer
    b       .Ldiag_text_next
.Ldiag_text_return:
    mov     w1, w15
    mov     x30, x17
    ret

// x0=value, w1=x, w2=y; exactly 16 uppercase hex digits. Return next x in w1.
probe_diag_hex64:
.Ldiag_hex64:
    mov     x17, x30
    mov     x16, x0
    mov     w15, w1
    mov     w14, w2
    mov     w13, #60
.Ldiag_hex_next:
    lsr     x0, x16, x13
    and     w0, w0, #15
    cmp     w0, #10
    add     w3, w0, #55
    add     w0, w0, #48
    csel    w0, w0, w3, lo
    mov     w1, w15
    mov     w2, w14
    bl      .Ldiag_glyph
    add     w15, w15, #24
    subs    w13, w13, #4
    b.ge    .Ldiag_hex_next
    mov     w1, w15
    mov     x30, x17
    ret

// Leaf: w0=ASCII, w1=x, w2=y. Only x0-x12 and flags are modified. Lookup data
// is PC-relative and read-only. Space and unsupported characters draw nothing.
probe_diag_glyph:
.Ldiag_glyph:
    // Preserve logical bounds; the base translates every pixel by2048 rows.
    // Unsigned comparisons also reject negative x/y values.
    cmp     w1, #1420
    b.hi    .Ldiag_glyph_return
    cmp     w2, #137
    b.lo    .Ldiag_glyph_return
    cmp     w2, #934
    b.hi    .Ldiag_glyph_return
    adr     x3, .Ldiag_characters
    mov     w4, #0
.Ldiag_lookup:
    ldrb    w5, [x3, x4]
    cbz     w5, .Ldiag_glyph_return
    cmp     w5, w0
    b.eq    .Ldiag_found
    add     w4, w4, #1
    b       .Ldiag_lookup
.Ldiag_found:
    adr     x3, .Ldiag_font
    mov     w5, #7
    madd    x3, x4, x5, x3         // Seven 5-bit rows per character
    mov     w4, #0                 // Glyph row 0..6
    // Proven diagnostic black, also correct for the photo-supported BGRX
    // pipeline admitted by FIX2. The low byte is blue, not reserved.
    movz    w0, #0xff00, lsl #16
    movz    x12, #0xcab4, lsl #16 // Translated base; all computed writes in band
.Ldiag_glyph_row:
    ldrb    w5, [x3, x4]
    mov     w6, #0                 // Vertical replication 0..2
.Ldiag_subrow:
    mov     w11, #4
    madd    w7, w4, w11, w2
    add     w7, w7, w6
    mov     w11, #5760
    madd    x10, x7, x11, x12
    add     x10, x10, x1, lsl #2
    mov     w8, #0                 // Glyph column 0..4
.Ldiag_glyph_column:
    mov     w11, #4
    sub     w11, w11, w8
    lsr     w11, w5, w11
    tbz     w11, #0, .Ldiag_skip_column
    mov     w9, #4
.Ldiag_black_pixels:
    str     w0, [x10], #4
    subs    w9, w9, #1
    b.ne    .Ldiag_black_pixels
    b       .Ldiag_column_done
.Ldiag_skip_column:
    add     x10, x10, #16
.Ldiag_column_done:
    add     w8, w8, #1
    cmp     w8, #5
    b.lo    .Ldiag_glyph_column
    add     w6, w6, #1
    cmp     w6, #4
    b.lo    .Ldiag_subrow
    add     w4, w4, #1
    cmp     w4, #7
    b.lo    .Ldiag_glyph_row
.Ldiag_glyph_return:
    ret
probe_diag_glyph_end:

probe_diag_characters:
.Ldiag_characters: .asciz "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ:-+=/.?_\\"
probe_diag_font:
.Ldiag_font:
    .byte 0x0e,0x11,0x13,0x15,0x19,0x11,0x0e // 0
    .byte 0x04,0x0c,0x04,0x04,0x04,0x04,0x0e // 1
    .byte 0x0e,0x11,0x01,0x02,0x04,0x08,0x1f // 2
    .byte 0x1e,0x01,0x01,0x0e,0x01,0x01,0x1e // 3
    .byte 0x02,0x06,0x0a,0x12,0x1f,0x02,0x02 // 4
    .byte 0x1f,0x10,0x10,0x1e,0x01,0x01,0x1e // 5
    .byte 0x0e,0x10,0x10,0x1e,0x11,0x11,0x0e // 6
    .byte 0x1f,0x01,0x02,0x04,0x08,0x08,0x08 // 7
    .byte 0x0e,0x11,0x11,0x0e,0x11,0x11,0x0e // 8
    .byte 0x0e,0x11,0x11,0x0f,0x01,0x01,0x0e // 9
    .byte 0x0e,0x11,0x11,0x1f,0x11,0x11,0x11 // A
    .byte 0x1e,0x11,0x11,0x1e,0x11,0x11,0x1e // B
    .byte 0x0e,0x11,0x10,0x10,0x10,0x11,0x0e // C
    .byte 0x1e,0x11,0x11,0x11,0x11,0x11,0x1e // D
    .byte 0x1f,0x10,0x10,0x1e,0x10,0x10,0x1f // E
    .byte 0x1f,0x10,0x10,0x1e,0x10,0x10,0x10 // F
    .byte 0x0e,0x11,0x10,0x17,0x11,0x11,0x0e // G
    .byte 0x11,0x11,0x11,0x1f,0x11,0x11,0x11 // H
    .byte 0x0e,0x04,0x04,0x04,0x04,0x04,0x0e // I
    .byte 0x07,0x02,0x02,0x02,0x12,0x12,0x0c // J
    .byte 0x11,0x12,0x14,0x18,0x14,0x12,0x11 // K
    .byte 0x10,0x10,0x10,0x10,0x10,0x10,0x1f // L
    .byte 0x11,0x1b,0x15,0x15,0x11,0x11,0x11 // M
    .byte 0x11,0x19,0x19,0x15,0x13,0x13,0x11 // N
    .byte 0x0e,0x11,0x11,0x11,0x11,0x11,0x0e // O
    .byte 0x1e,0x11,0x11,0x1e,0x10,0x10,0x10 // P
    .byte 0x0e,0x11,0x11,0x11,0x15,0x12,0x0d // Q
    .byte 0x1e,0x11,0x11,0x1e,0x14,0x12,0x11 // R
    .byte 0x0f,0x10,0x10,0x0e,0x01,0x01,0x1e // S
    .byte 0x1f,0x04,0x04,0x04,0x04,0x04,0x04 // T
    .byte 0x11,0x11,0x11,0x11,0x11,0x11,0x0e // U
    .byte 0x11,0x11,0x11,0x11,0x11,0x0a,0x04 // V
    .byte 0x11,0x11,0x11,0x15,0x15,0x1b,0x11 // W
    .byte 0x11,0x11,0x0a,0x04,0x0a,0x11,0x11 // X
    .byte 0x11,0x11,0x0a,0x04,0x04,0x04,0x04 // Y
    .byte 0x1f,0x01,0x02,0x04,0x08,0x10,0x1f // Z
    .byte 0x00,0x04,0x04,0x00,0x04,0x04,0x00 // :
    .byte 0x00,0x00,0x00,0x1f,0x00,0x00,0x00 // -
    .byte 0x00,0x04,0x04,0x1f,0x04,0x04,0x00 // +
    .byte 0x00,0x00,0x1f,0x00,0x1f,0x00,0x00 // =
    .byte 0x01,0x02,0x02,0x04,0x08,0x08,0x10 // /
    .byte 0x00,0x00,0x00,0x00,0x00,0x06,0x06 // .
    .byte 0x0e,0x11,0x01,0x02,0x04,0x00,0x04 // ?
    .byte 0x00,0x00,0x00,0x00,0x00,0x00,0x1f // _
    .byte 0x10,0x08,0x08,0x04,0x02,0x02,0x01 // backslash
.balign 4
