# From the six-core control to G76J

[Reproduce the table checks](README.md) · [CPU observations](evidence/windows.json) · [Clock observations](evidence/clocks.json)

## December 11, 2026 • Migration and boot order

The [December 10 comparison](../sec90-2026-12-10/) identified a secondary-processor initialization path that avoided a load instruction which trapped on CPU6. That comparison used 23H2 **22631.7711**, with kernel **22621.7699**. The phone subsequently ran a fresh Korean Windows 11 Pro ARM64 installation at **22631.7714**. The later kernel-debug session identified **22621.7714**. These are separate builds.

The migration verified 521 readback ranges and compared the partition tables before and after the transfer. On the first restart into Windows setup the user reported no touch response. A cold start restored touch at the same screen. This observation left the warm-start cause open.

The following table pairs the configured processor order with reports from the phone. An enumeration count alone cannot establish which physical cores ran a thread.

| Trial | Published physical CPUs, in order | What the user observed |
| --- | --- | --- |
| Six-core control | 0, 1, 2, 3, 4, 5 | Windows reported six cores. |
| First six-core M4 variant | 0, 2, 3, 4, 5, 6 | Black screen and restart after the progress ring. A subsequent attempt showed `0xC000021A`. |
| Two-core M4 | 0, 6 | Windows showed two cores. A later button press coincided with a reset. |
| Three-core M4 | 0, 4, 6 | `CRITICAL_PROCESS_DIED`. |
| Four-core M4 | 0, 2, 3, 6 | Windows booted and shut down. |
| Reordered six-core M4, December 12 | 0, 2, 3, 6, 4, 5 | Six cores appeared. A shutdown request was followed by a restart. |
| Seven-core M4, December 12 | 0, 2, 3, 6, 7, 4, 5 | Windows showed seven logical processors. |

The two six-core M4 variants selected the same physical cores. Moving the M4 ahead of the A75 pair coincided with successful startup. The Windows initialization sequence at the earlier failure was never captured. The comparison supports keeping this order and leaves the root cause unresolved.

## December 12 • What kernel debugging added

A Windows observer ran a thread pinned to each of the seven logical processors. Kernel debugging then linked each Windows affinity and processor model to a GIC interface. This resolved which of the two M4s occupied each slot. The initial KD1 observation showed one firmware class for all cores. The inspected kernel's fallback ranked processor part numbers across vendors, putting Samsung's `0x003` below Arm's `0xD05` and `0xD0A`.

HETERO2 assigned explicit processor efficiency classes in the ACPI Multiple APIC Description Table (MADT). In a second hardware observation all seven Hardware Abstraction Layer (HAL) values matched the published classes. Six kernel fields per processor agreed with the prediction made from the earlier build analysis.

| Core | KD1 performance | HETERO2 GICC / HAL | Performance / energy-saving scheduling | CPU Set efficiency / scheduling |
| --- | ---: | ---: | ---: | ---: |
| A55 | 1 | 0 / 0 | 0 / 2 | 0 / 0 |
| A75 | 1 | 1 / 1 | 1 / 1 | 1 / 1 |
| M4 | 0 | 2 / 2 | 2 / 0 | 1 / 2 |

The six comparisons per row in [windows.json](evidence/windows.json) use the initial and current architecture classes (`early`, `arch`), the two scheduling classes (`performance`, `efficiency`) and both CPU Set fields. The CPU Set efficiency value alone collapses A75 and M4 into one group.

**Placement sample.** Before the change, HighQoS ended on M4 in 2 of 32 samples and EcoQoS in 30 of 32. The subsequent user-reported screen showed HighQoS on M4 in 23 of 32 and EcoQoS on A55 in 29 of 32, with no EcoQoS endpoint on M4. The older observer marked that run partial because it expected all GICC classes to be zero. Each sample records the processor at the end of 16 ms of work. Throughput, power, residence time and long-term scheduler behavior remain unmeasured.

**Clock sample.** A separate kernel stop showed stable, selected PLLs. Applying `26 MHz × M / (P × 2^S)` to the [three control words](evidence/clocks.json) yielded 1,053 MHz for A55, 1,222 MHz for A75 and 1,378 MHz for M4. All seven processor control blocks agreed. A single stop provides no evidence of a dynamic frequency transition.

**Shutdown remains open.** A separate stop during shutdown captured bug check `0xA`. A nested page fault involved an invalid prototype page-table entry address. One bit distinguished the entry from the private transition value reconstructed from the page-frame record. The writer and the role of shutdown remain unknown. No evidence connects this event conclusively to the earlier six-core restart.

## December 13–14 • Application compatibility and XTA3

The firmware probes had reported the RCpc instruction feature on the A55 and A75 samples and its absence on the M4 sample. The 23H2 system nevertheless exposed processor feature 45 as available. Investigating a large accumulation of Windows Error Reporting processes uncovered a separate application compatibility problem.

| Step | Evidence on the phone | Limit |
| --- | --- | --- |
| First exception | Edge Update and two successive error reporters held illegal-instruction exceptions (`0xC000001D`) at the same `LDAPRB` instruction in a translated x86 NTDLL module. | The saved contexts identify the instruction. The physical processor at the exception is unknown. |
| XTA1 | The translation setting was present. Two reporters still shared a cached translation containing `LDAPR`. | An existing mapping can outlive a settings change. The generation settings of that module were unknown. |
| XTA2 | After isolating one cached NTDLL translation, exceptions appeared in translated KERNELBASE, UCRTBASE and DBGHELP. | Replacing just the first module left other translations in use. |
| XTA3 | The applied record covered 192 cached x86 modules totaling 41,993,258 bytes. The first inspection at about 143 seconds of uptime and a later Explorer investigation both found zero matching WerFault processes. | A GPU diagnostic changed in the same deployment. The observations do not establish causality, complete regeneration, or lasting compatibility. |

A subsequent Explorer stall included a synchronous request waiting in another process's receive queue. The relationship to slow downloads and the translation failures remains unresolved.

## December 14–17 • Scope of the final Windows configuration

The G76J boot profile retained the HETERO2 CPU order and classes and added a distinct JOB memory resource for the G76M ACPI device. The user reported the MMU4 diagnostic passed on G76J. Later work kept the seven-core configuration, KD1 and XTA3 as the Windows reference for the GPU experiments. The later WV1 driver was prepared locally. An ACPI resource, driver start or CPU-side table check alone cannot demonstrate GPU job completion or graphics acceleration.

The public [host fixture](README.md) reproduces the G76J table digests with the same CPU source files used for HETERO2. The per-processor Windows data came from the earlier HETERO2 and KD1 sessions. The XTA3 evidence consists of the observations above. Repeating the installation, application workload, debugger capture or translation-cache experiment requires separately obtained software and hardware beyond this source example.
