; SPDX-License-Identifier: BSD-2-Clause-Patent
; Owned DMA RAM only: caller proves alignment, exact word count, ownership.
; All pointers must be 8-byte aligned. No MMIO, barriers, pair/SIMD accesses,
; stack, callee-saved registers or hidden overread. Zero words touches nothing.
; One call per range instead of per word. Caller handles byte prologue/tail.
        AREA |.text|, CODE, READONLY, ALIGN=2
        EXPORT NufNcFillWords
        EXPORT NufNcCopyWords
        EXPORT NufNcReadPayloadWords
        EXPORT NufNcMatchGuardPage
        EXPORT NufNcMatchWords

NufNcFillWords PROC
        cbz w2, fill_end
fill_loop
        str x1, [x0], #8
        subs w2, w2, #1
        b.ne fill_loop
fill_end
        ret
        ENDP

NufNcCopyWords PROC
        cbz w2, copy_end
copy_loop
        ldr x3, [x1], #8
        str x3, [x0], #8
        subs w2, w2, #1
        b.ne copy_loop
copy_end
        ret
        ENDP

; x0 = private WB scratch or caller's WB output, x1 = retired NC payload.
; Disjoint 8-byte aligned ranges. Each group reads four consecutive words
; exactly once, then stores them in order; no wider memory accesses.
NufNcReadPayloadWords PROC
        cmp w2, #4
        b.lo payload_tail
payload_group
        ldr x3, [x1]
        ldr x4, [x1, #8]
        ldr x5, [x1, #16]
        ldr x6, [x1, #24]
        str x3, [x0]
        str x4, [x0, #8]
        str x5, [x0, #16]
        str x6, [x0, #24]
        add x1, x1, #32
        add x0, x0, #32
        sub w2, w2, #4
        cmp w2, #4
        b.hs payload_group
payload_tail
        cbz w2, payload_done
payload_word
        ldr x3, [x1], #8
        str x3, [x0], #8
        subs w2, w2, #1
        b.ne payload_word
payload_done
        ret
        ENDP

; x0 = one complete 4 KiB aligned-word guard range, x1 = expected fill,
; x2 = pair of captured actual/expected words on error. Four scalar loads
; are compared before touching the next group, exactly as in NufNcMatchWords.
; The base remains in x0 so the error-only path can calculate the first
; mismatch; the success loop needs only one counter per 128 bytes.
NufNcMatchGuardPage PROC
        mov x3, x0
        mov w4, #32
guard_loop
        ldr x5, [x3]
        ldr x6, [x3, #8]
        ldr x7, [x3, #16]
        ldr x8, [x3, #24]
        cmp x5, x1
        ccmp x6, x1, #0, eq
        ccmp x7, x1, #0, eq
        ccmp x8, x1, #0, eq
        b.ne guard_bad_0
        ldr x5, [x3, #32]
        ldr x6, [x3, #40]
        ldr x7, [x3, #48]
        ldr x8, [x3, #56]
        cmp x5, x1
        ccmp x6, x1, #0, eq
        ccmp x7, x1, #0, eq
        ccmp x8, x1, #0, eq
        b.ne guard_bad_32
        ldr x5, [x3, #64]
        ldr x6, [x3, #72]
        ldr x7, [x3, #80]
        ldr x8, [x3, #88]
        cmp x5, x1
        ccmp x6, x1, #0, eq
        ccmp x7, x1, #0, eq
        ccmp x8, x1, #0, eq
        b.ne guard_bad_64
        ldr x5, [x3, #96]
        ldr x6, [x3, #104]
        ldr x7, [x3, #112]
        ldr x8, [x3, #120]
        cmp x5, x1
        ccmp x6, x1, #0, eq
        ccmp x7, x1, #0, eq
        ccmp x8, x1, #0, eq
        b.ne guard_bad_96
        add x3, x3, #128
        subs w4, w4, #1
        b.ne guard_loop
        mov w0, #512
        ret
guard_bad_96
        add x3, x3, #96
        b guard_bad_0
guard_bad_64
        add x3, x3, #64
        b guard_bad_0
guard_bad_32
        add x3, x3, #32
guard_bad_0
        sub x3, x3, x0
        lsr x0, x3, #3
        cmp x5, x1
        b.ne guard_capture
        add w0, w0, #1
        mov x5, x6
        cmp x5, x1
        b.ne guard_capture
        add w0, w0, #1
        mov x5, x7
        cmp x5, x1
        b.ne guard_capture
        add w0, w0, #1
        mov x5, x8
guard_capture
        str x5, [x2]
        str x1, [x2, #8]
        ret
        ENDP

; x0=DMA, x1=independent aligned WB expected or NULL, x2=fill,
; w3=count, x4=actual/expected capture. Return first mismatch or count.
; Four independent scalar loads per full block; no pair/vector/speculative
; address beyond count. First mismatch is captured without volatile reread.
NufNcMatchWords PROC
        mov w5, #0
        cbz w3, match_end
        cbnz x1, expected_block_test
        and w8, w3, #0xfffffffc
        cbz w8, fill_tail
fill_block
        ldr x6, [x0]
        ldr x9, [x0, #8]
        ldr x10, [x0, #16]
        ldr x11, [x0, #24]
        ; Keep Z set only if every word matches. NZCV=0 on a skipped
        ; comparison keeps any earlier mismatch visible to the final branch.
        cmp x6, x2
        ccmp x9, x2, #0, eq
        ccmp x10, x2, #0, eq
        ccmp x11, x2, #0, eq
        b.ne fill_block_bad
        add w5, w5, #4
        add x0, x0, #32
        cmp w5, w8
        b.lo fill_block
        b fill_tail
fill_block_bad
        ; Resolve the earliest differing word from the four captured loads.
        mov x7, x2
        cmp x6, x7
        b.ne match_bad
        add w5, w5, #1
        mov x6, x9
        cmp x6, x7
        b.ne match_bad
        add w5, w5, #1
        mov x6, x10
        cmp x6, x7
        b.ne match_bad
        add w5, w5, #1
        mov x6, x11
        b match_bad
fill_tail
        cmp w5, w3
        b.hs match_end
        ldr x6, [x0], #8
        mov x7, x2
        cmp x6, x7
        b.ne match_bad
        add w5, w5, #1
        b fill_tail
expected_block_test
        sub w8, w3, w5
        cmp w8, #4
        b.lo expected_tail
        ldr x6, [x0]
        ldr x9, [x0, #8]
        ldr x10, [x0, #16]
        ldr x11, [x0, #24]
        ldr x7, [x1]
        ldr x12, [x1, #8]
        ldr x13, [x1, #16]
        ldr x14, [x1, #24]
        cmp x6, x7
        b.ne match_bad
        add w5, w5, #1
        mov x6, x9
        mov x7, x12
        cmp x6, x7
        b.ne match_bad
        add w5, w5, #1
        mov x6, x10
        mov x7, x13
        cmp x6, x7
        b.ne match_bad
        add w5, w5, #1
        mov x6, x11
        mov x7, x14
        cmp x6, x7
        b.ne match_bad
        add w5, w5, #1
        add x0, x0, #32
        add x1, x1, #32
        b expected_block_test
expected_tail
        cmp w5, w3
        b.hs match_end
        ldr x6, [x0], #8
        ldr x7, [x1], #8
        cmp x6, x7
        b.ne match_bad
        add w5, w5, #1
        b expected_tail
match_bad
        str x6, [x4]
        str x7, [x4, #8]
match_end
        mov w0, w5
        ret
        ENDP
        END
