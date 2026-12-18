# How far the Mali-G76 actually ran

[Back to the source and build guide](README.md)

The SM-N976N reached Windows GPU identification, power-state changes, interrupt diagnostics and CPU-side memory tests. A successful GPU job would require evidence of a job completion **and** an independently checked value in the private buffer. Phase 1 ended before a phone produced that evidence.

This summary covers 13–17 December 2026. A phone observation identifies what a diagnostic displayed or saved on this device. A user report identifies a result relayed without an independent readback. Model results use synthetic inputs. The source archive omits phone photographs, live debugger output and device-specific identifiers.

## Windows observations

| Milestone | Evidence | Finding and limit |
| --- | --- | --- |
| ID1 | Saved Windows diagnostic | Both GPU ID samples returned `0x72110000`. Shader presence was `0x00770077` with one tiler and one L2 present. Presence describes hardware inventory. |
| POWER1 FIX2 | User report | Twelve shader cores became ready. The counter advanced by 786,408 cycles and displayed 155.98 MHz. The driver stopped the counter and retired the shaders while retaining the tiler and L2. The reading covers one short interval. |
| MMU3 through FIX4 | Saved diagnostics, user reports and screens | The original MMU test timed out. FIX1 recorded early rejection of the first callback's message ID and a separate cleanup failure. Further trials isolated the acknowledgement path. FIX4 reported a conditional clear with both MMU raw status and GPU status returning to zero. |
| MMU4 and JOB1 | User reports | The G76J resource layout and then a diagnostic JOB interrupt passed. The driver raised the test event itself. |
| MMU6 | Phone screen followed by saved Windows reports | The three interrupt checks accepted and acknowledged their events. The fourth address-space sample, taken after JOB interrupt retirement, still agreed with the first three. Two matching 1,944-byte reports supported the `PARTIAL` result. |

### What MMU6 measured

The [G76J resource contract](source/mmu6/irq/Probe.h) separates GPU control, memory management (MMU) and job scheduling (JOB). The control interrupt at GSI 321 came from a cache completion. The MMU and JOB checks used diagnostic events at GSI 319 and 320. That distinction matters when assessing a future JOB DONE notification from a real workload.

The driver sampled eight GPU address spaces (AS0–AS7). All eight matched the empty LEGACY pattern, with a mask of `FF`. The explicit UNMAPPED mask was `00`. Four agreeing samples leave gaps in time and provide no hardware lease. The CPU model exercised detach, attach, page-table walking, teardown and restoration. The corresponding hardware ownership and root-write counters stayed zero. The fixed hold mask `0x1F` represents five unresolved conditions, including ownership and safe release.

## Firmware observations

G76J and NVOB were separate configurations. G76J used a Windows diagnostic at `N97G0004`. NVOB split GPU resource reservation (`N97G0006`, .19) from an ACPI NVS metadata reader (`N97N0001`, .18). Both NVOB devices started. The GPU component retained resource descriptions without mapping GPU registers or connecting interrupts. The reader performed 512 block reads and one header recheck across the 128 KiB handoff. Neither component claimed an address space.

The firmware branch explored what could be established before Windows took control. The user reported Windows entry after every photographed trial below, through FJC0.

| Trial | Result | What remains uncertain |
| --- | --- | --- |
| FJRO | Eight address spaces read. Job slot JS0 reported `0x20E`, including SET_VALUE capability. GPU raw interrupt status contained `0x100`. | Capability alone gives no execution result. |
| FJM6 | The memory checks passed. The proposed 128 KiB GPU pool and the separate 128 KiB CPU NVS region were outside the Windows managed RAM ranges in a later same-boot check. | Reservation says nothing about bus translation, GPU access or outstanding traffic across a reset. |
| FJA7 | Two 320-byte comparisons of the eight address spaces agreed, with zero-field masks `FF` and CRC32 `ADC7574D`. | The screen summarizes the checks. It contains no complete raw AS capture or proof of exclusive use. |
| FJP8 | Two idle observations were separated by a 500 ms gap. Each reported 376 stable PLL samples out of 377 and one transition. | The transition direction was ambiguous. The gap itself was unsampled. |
| FJN9 | The firmware returned from a single NOP register write and restored page permissions. Raw status remained `0x100`. Both PLL surveys showed the first sample low and the rest high. | A write-only NOP supplied no acceptance signal. No job or GPU DMA was submitted. |
| FJC0 | `SKIP`, phase 02, fault 03, zero writes. The counter path never started. | An ARM64 replay reproduced the rejection both with a low first PLL sample in the extra survey and with a different raw status. The physical cause remains unresolved. |
| FJC1 | An instrumented build retained the existing checks and added failure detail. | No phone result. Work on this path paused here. |

The firmware work exposed a specific lifetime question. A later boot could reuse the proposed memory before all earlier bus traffic had drained. The tests did not establish a reset-time drain guarantee. The Windows experiment instead confines its attempted transaction to a single device power interval and a private Windows allocation. This still leaves forced removal and power loss unresolved.

## WV1 acceptance criteria

The [Windows binding](source/wv1/irq/Memory.h) and [transaction engine](source/wv1/irq/WvEngine.h) define one fixed `WRITE_VALUE` to a private result word. The design offers no caller-selected command, target address or register interface.

| Stage | Required checks |
| --- | --- |
| Admission | G76J resources, a prior MMU6 report, eligible startup state and a one-attempt record. [Power checks](source/wv1/irq/Probe.c) cover the GPU ID, clocks, domains, idle slots and readiness. |
| Memory | Eleven aligned 4 KiB pages in a low-address WDF common buffer. The driver checks every CPU physical page against the adapter's logical address. Only the data page is a GPU leaf. |
| Job | One address space (AS0), one job slot (JS0) and one constant (`0xC0FFEE42`). Interrupt masks stay clear. Bounded polling must find the expected raw JOB DONE event alone, with no MMU, GPU or AS fault. |
| Retirement | Event acknowledgement, a fresh cache completion, MMU lock and flush, root removal, explicit UNMAPPED state, idle checks and unchanged peer address spaces. |
| Result | Exception status 1 and the exact result word, plus byte comparisons of guards, tables and all other data. Shader retirement, power checks and verified buffer release complete the normal path. |

### The eleven-page model

| Page | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Role | Guard | L0 | Guard | L1 | Guard | L2 | Guard | L3 | Guard | Job and result | Guard |

The [fixture](source/wv1/tests/legacy.py) uses symbolic addresses. Its walker checks the four table levels and an execute-never data leaf. The [test harness](source/wv1/tests/wv_test.c) can withhold copyback, corrupt individual words, stall clocks and inject peer activity. A successful host run means the code reached the expected decisions under those inputs.

On uncertain completion after publication, the binding retains the buffer and refuses ordinary stop and removal requests. That protection depends on the live framework objects. Forced teardown, sudden power loss and reset can invalidate the assumption. Real bus routing, cache attributes and visibility, MMU operation, GPU execution and recovery have no WV1 hardware result.

### Historical validation

The local ARM64 WDK builds passed `InfVerif /w`. Separate WV1 binding tests exercised 41 D0 and 10 clock cases. A Windows ARM64 VM ran 267 simulated lifecycle scenarios. The Windows API, driver store and restart behavior in those scenarios were simulated. No actual installation or GPU transaction was measured in the VM. The public [test runner](check.py) reproduces the MMU6 callback tests and WV1 engine tests. The former deployment tools, VM scenarios and private baseline records are outside that offline suite.
