# Phase 1 • From a boot screen to Windows on seven cores

[Repository](../README.md) · [한국어](../README.ko.md) · [Reproduce the public work](REPRODUCE.md)

**SM-N976N, Exynos 9825 · October–December 2026**

The endpoint is Windows 11 23H2 ARM64 running on the phone, with experimental firmware and drivers. This log follows the experiments that changed the design. The SEC numbers identify project milestones. A FIX or driver build number has meaning within its own series.

| Evidence | How to read it |
| --- | --- |
| Phone | Diagnostics, saved Windows observations or a tester report. Different rows can come from different boots. |
| Host | A compiler, static verifier or CPU model ran on a development machine. |
| VM | A virtual machine exercised software behavior. The phone’s GPU, UFS and radio were absent. |
| Open | The result needed to close the question was never observed or remained ambiguous. |

## October • Establish the handoff

1. **Early probes.** The starting point was the running Samsung boot chain. The device tree suggested memory reservations, the display buffer, UART and timer settings. The team then tested framebuffer output, the actual DT passed in at entry, an image-owned stack and exception handling. A DT address by itself could not establish power, ownership or permission to use it.
2. **SEC20–25, October 12–13.** The tester transcribed a 26 MHz timer, the standard CRC32 check value `CBF43926` and an application return on SEC20. A memory FAT volume and parent/child EFI application tests followed. The first observed Windows EFI entry led to separate work on variables and file paths.
3. **SEC28–42.** A stalled display, an exclusive-load exception and a later `WINDOWS ERROR WAIT` screen were useful checkpoints. SEC38 FIX1 was kept as a comparison point. The code converged on a small entry adapter and upstream EDK II services. See the [entry wrapper](../entry/), [SEC code](../N976nPlatformPkg/Sec/) and [architecture](ARCHITECTURE.md).
4. **SEC49–68, October 18–20.** Capacity and a 4 KiB UFS read came before GPT, volume recognition and authenticated FAT access. A partition-name assumption failed on the phone. Separating disk identity from a familiar label helped reach SYSTEM. The original SEC68 candidate then reached a physical Windows PE desktop. Its [one-CPU ACPI and memory limits](VALIDATION.md) belong to this milestone.

```mermaid
flowchart LR
    A[Samsung boot chain] --> B[ARM64 entry]
    B --> C[PhoneSec]
    C --> D[DXE and BDS]
    D --> E[Windows boot manager]
    E --> F[Windows PE]
    E --> G[Installed Windows]
    G --> H[Windows UFS and device drivers]
```

The two Windows paths used different media and firmware versions. The public G76J build stops before the proprietary Windows portion. See the [SEC68 build](BUILDING.md) for the separate historical media contract.

## Late October to November • Make Windows usable

| Work | Change | What the experiments taught us |
| --- | --- | --- |
| SEC69–76 | Identify touch power, pin routing, controller state and the handoff into Windows | Reading an ID, receiving a controller event and delivering an HID report are three different tests. |
| SEC77–84 | Move from pre-OS reads to a Windows storage driver and constrained volume access | The Windows storage stack must take over after ExitBootServices. UEFI file access alone cannot serve the running OS. |
| SEC85–87 | Investigate installation stalls and kernel debugging. Fresh deployment reached setup, first login and Audit Mode | A logo or progress ring could hide ongoing AppX work or a failed restart. The SEC85 diagnostic environment is archived. |
| SEC88–89 | Bring up four A55 cores, touch and native UFS. Follow resets, performance regressions and rollback | The MQ1 experiments exposed regressions. The [November comparison](PROGRESS.md) records why PROD1 was retained. |
| SEC89–90 | Test telemetry, controls, transfer sizes, memory attributes and Windows disk visibility | Read speed, visible partitions and data integrity require different checks. [Measurement boundaries](UFS_MEASUREMENT_NOTES.md) · [later comparisons](PLATFORM.md) · [HIDDEN1 replay](../experimental/sec90-storage/) |

The [November source archive](../experimental/sec89-2026-11-16/) includes later firmware, Windows drivers and their licenses. The [December 10 platform snapshot](../experimental/sec90-platform-2026-12-10/) preserves the A55 clock experiment, GPIO shutdown investigation and early wireless results. Later observations are collected in [Platform results](PLATFORM.md).

## December • Change the CPU configuration

The earlier six-core Windows configuration used four Cortex-A55 and two Cortex-A75 cores. On the first M4, a firmware diagnostic exposed an instruction compatibility issue. The [sampled kernel comparison](../experimental/sec90-2026-12-10/) identified a different path in 23H2. The test matrix then varied both the selected cores and their order.

| Windows 23H2 logical processor | Physical index | Core | Observed performance class |
| --- | --- | --- | --- |
| 0, 1, 2 | 0, 2, 3 | Cortex-A55 | 0 |
| 3, 4 | 6, 7 | Samsung M4 | 2 |
| 5, 6 | 4, 5 | Cortex-A75 | 1 |

Changing the order of the same six physical processors coincided with a successful boot. The seven-core sequence then reached Windows. CPU1 stayed out of the final set. The [kernel observation](../experimental/sec90-windows-23h2/observations.md) matched the three classes using affinity and processor model. The [host fixture](../experimental/sec90-windows-23h2/) independently reconstructs the MADT and PPTT. A single clock snapshot cannot establish sustained frequency or thermal stability.

Two more investigations mattered for everyday use. The XTA3 application-compatibility experiment ended with two observations free of the earlier matching faults, with Explorer stalls still unresolved. On BCM4375, increasing receive capacity exposed a second issue with receive filters. The Windows driver later saw two-way traffic, and the tester reported browsing. [Wireless replay and timing data](../experimental/sec90-peripherals/)

## December 13–17 • Separate GPU progress from execution

| Configuration | Last meaningful result | Evidence boundary |
| --- | --- | --- |
| **G76J** · `N97G0004` | Windows observed power, counters and three diagnostic interrupt paths. MMU6 .16 compared all eight address spaces. | A generated JOB interrupt demonstrated interrupt handling only. |
| **NVOB and firmware experiments** | FJM6 memory reservation, FJA7 address-space agreement and FJP8 idle surveys passed. FJN9 returned after a NOP write. | FJC0 stopped at phase 02, fault 03 with zero writes. The tester confirmed subsequent Windows entry. FJC1 remained deferred. |
| **G76J WV1 .20** | The Windows candidate targeted one AS0/JS0 `WRITE_VALUE` of `0xC0FFEE42`. Original work covered an ARM64 build, development signing, host fault injection and mock installation/return tests in a VM. | No physical job result, DMA retirement or accelerated WDDM rendering was demonstrated. |

The NVOB .18/.19 experiments and the G76J .16 return path belong to separate firmware contracts. The G76J code published here is the Windows research baseline. The most recent reported firmware screen was FJC0. See [evidence by experiment](../experimental/sec90-mali-g76/EVIDENCE.md) and [driver models](../experimental/sec90-mali-g76/).

## What remains open

Phase 1 ended with a working experimental desktop and these outstanding questions. There is no claim of eight-core operation, universal Windows build compatibility, production power management, sustained wireless reliability, complete USB or audio support, or graphics acceleration. The public package preserves source and replayable checks. It excludes private captures, matched installation media, signed distributions and recovery images.
