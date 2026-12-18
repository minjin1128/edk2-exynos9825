// SPDX-License-Identifier: MIT
// Private to the single-CPU, MMU-off SEC diagnostic.
// ACPI, PCI bus drivers and Windows never use these vectors.
.text
.p2align 2
.globl N976nWifiCfgRead32
N976nWifiCfgRead32:
    cbz x1, .Lreject
    // CFG page: standard header, six BAR DWORDs, subsystem and ROM BAR.
    mov w7, wzr
    cmp w0, #0x30
    b.eq .Laddress
    cmp w0, #0x2c
    b.eq .Laddress
    tst w0, #3
    b.ne .Lreject
    cmp w0, #0x24
    b.hi .Lreject
    b .Laddress

// A write can have reached the endpoint even when a synchronous abort is
// reported. The caller journals the possible change before entry and must
// inspect/restore it before handing anything to the OS.
.globl N976nWifiCfgWriteBar32
N976nWifiCfgWriteBar32:
    cmp w0, #0x10
    b.lo .Lreject
    cmp w0, #0x1c
    b.hi .Lreject
    tst w0, #3
    b.ne .Lreject
    cmn w1, #1                  // sizing value, both halves
    b.eq .LbarWrite
    tbnz w0, #2, .LbarHigh
    cmp w1, #4                  // original low DWORD
    b.eq .LbarWrite
    cmp w0, #0x10               // temporary assignment only to BAR0
    b.ne .Lreject
    movz w4, #4
    movk w4, #0x1440, lsl #16
    cmp w1, w4
    b.ne .Lreject
    b .LbarWrite
.LbarHigh:
    cbnz w1, .Lreject           // original high DWORD
.LbarWrite:
    mov w5, w1
    mov w7, #1
    b .Laddress

.Laddress:
    movz x2, #0xe000
    movk x2, #0x14ff, lsl #16
    add x2, x2, w0, uxtw
    b .Lchecked
// SEC only. The MEM aperture contains one permitted aligned read at +0x3000.
.globl N976nWifiBarRead32
N976nWifiBarRead32:
    mov w7, #2
    mov x1,x0
    cbz x1,.Lreject
    movz x2,#0x3000
    movk x2,#0x1440,lsl #16
    b .Lchecked
// RC-local policy observation. There is no caller-supplied address or offset.
.globl N976nWifiPolicyRead32
N976nWifiPolicyRead32:
    mov w7, wzr
    mov x1,x0
    cbz x1,.Lreject
    movz x2,#0x08d0
    movk x2,#0x13f0,lsl #16
.Lchecked:
    mrs x4,CurrentEL
    cmp x4,#4
    b.ne .Lreject
    mrs x4,SCTLR_EL1
    tbnz x4,#0,.Lreject
    tbnz x4,#2,.Lreject
    tbnz x4,#12,.Lreject
    mrs x3, DAIF
    and x4, x3, #0x3c0
    cmp x4, #0x3c0
    b.ne .Lreject
    mrs x4, SPSel
    cbz x4, .Lreject
    mrs x9, VBAR_EL1
    adr x4, N976nWifiCfgVectors
    tst x4, #2047
    b.ne .Lreject
    dsb sy
    msr VBAR_EL1, x4
    isb
    msr DAIFClr, #4
    isb
    cbz w7, .LconfigLoad
    cmp w7, #1
    b.ne .LnegativeLoad
.LbarStore:
    str w5, [x2]
    b .LaccessReturned
.LnegativeLoad:
    ldr w5, [x2]
    b .LaccessReturned
.LconfigLoad:
    ldr w5, [x2]
.LaccessReturned:
    mov w0, #1
    b .Lrestore
.LmatchedNegative:
    mov w0, #2
    b .Lrestore
.LaccessFailed:
    mov w0, #0
.Lrestore:
    dsb sy
    hint #0x10                 // ESB where FEAT_RAS exists; async vector stays terminal
    isb
    msr DAIF, x3
    isb
    msr VBAR_EL1, x9
    isb
    cbz w0, .Lreturn
    cmp w7, #2
    b.eq .LpublishNegative
    cbnz w7, .Lreturn
    str w5, [x1]
    ret
.LpublishNegative:
    cmp w0, #2
    b.eq .LpublishAbort
    str w5, [x1,#24]           // Value, normal return only
    ret
.LpublishAbort:
    str w11, [x1,#40]          // Esr, exact synchronous abort only
    str w12, [x1,#44]          // Far, verified equal to fixed low address
.Lreturn:
    ret
.Lreject:
    mov w0, #0
    ret

.p2align 11
.globl N976nWifiCfgVectors
N976nWifiCfgVectors:
.rept 4
    b .Lfatal
    .space 124
.endr
    b .Lsync
    .space 124
.rept 11
    b .Lfatal
    .space 124
.endr
.Lsync:
    mrs x4, ELR_EL1
    // Require the actual access PC and matching ESR direction.
    adr x6, .LconfigLoad
    cbz w7, .LcheckPc
    adr x6, .LbarStore
    cmp w7, #1
    b.eq .LcheckPc
    cmp w7, #2
    b.ne .Lfatal
    adr x6, .LnegativeLoad
.LcheckPc:
    cmp x4, x6
    b.ne .Lfatal
    mrs x4, ESR_EL1
    ubfx x6, x4, #26, #6
    cmp x6, #0x25
    b.ne .Lfatal
    and w6, w4, #63
    cmp w6, #0x10
    b.ne .Lfatal
    ubfx w6, w4, #6, #1
    cmp w7, #1
    cset w8, eq
    cmp w6, w8
    b.ne .Lfatal
    tbnz w4, #7, .Lfatal   // stage-1 table walk
    tbnz w4, #8, .Lfatal   // cache maintenance
    tbnz w4, #10, .Lfatal  // FAR not valid
    mov x11, x4
    mrs x12, FAR_EL1
    cmp x12, x2
    b.ne .Lfatal
    adr x4, .LaccessFailed
    cmp w7, #2
    b.ne .Lresume
    adr x4, .LmatchedNegative
.Lresume:
    msr ELR_EL1, x4
    eret
.Lfatal:
    // Every slot in the verified caller's original wrapper is a terminal
    // reporter. Return vector ownership before executing it; never egress to OS.
    msr DAIFSet, #15
    msr VBAR_EL1, x9
    isb
    br x9
