# SM-N976N platform results

**Phase 1 · Exynos 9825 · November–December 2026**

Windows reached the desktop on the phone. The most useful change since the [December 10 snapshot](../experimental/sec90-platform-2026-12-10/) was a working Wi-Fi data path on Windows 11 23H2. The tester reached a public website. Separate driver counters confirmed an authorized port and traffic in both directions. Connection loss, input stalls and shutdown failures still occurred across these experiments.

These observations span several boots, processor configurations and driver versions. **Device** refers to counters or diagnostics read from the phone. **Reported** refers to what the tester saw. **Host** and **VM** refer to tests without the phone's hardware. The build labels below identify separate experiments.

[Recalculate the measurements](../experimental/sec90-peripherals/) · [View the public data](../experimental/sec90-peripherals/measurements.json) · [Evidence index](#evidence-index)

## What worked, and where it stopped

| Area | Strongest observation | Remaining limitation |
| --- | --- | --- |
| Display and boot | **Reported** · The inherited framebuffer and [UEFI graphics output](../N976nPlatformPkg/Drivers/N976nGopDxe/N976nGop.c) carried diagnostics into the Windows boot process. The tester reached the desktop on the earlier four-core image and setup on 23H2. | A visible desktop does not establish GPU rendering or accelerated display support. |
| Touch | **Device** · On 23H2 with seven logical processors, WARM2 FIX1 completed 327 of 327 single reads, two of two batch reads and 315 successful HID reports with zero reported HID failures. | Neither of the two new recovery branches ran in that sample. Earlier runs lost input, including a warm boot into setup where a cold boot restored touch. |
| Side keys | **Reported** · Volume keys worked in Windows. In one 23H2 four-core configuration the power button toggled the screen, and shutdown completed. | On a two-core configuration a reset followed a power-button press. Its cause is unknown. Screen toggling gives no evidence of suspend or wake. |
| A55 clock | **Device** · WIN2 FIX1 measured the shared PLL at 1,053 → 1,950 → 1,053 MHz over one load cycle on the earlier four-core Windows build. | The Windows speed display was sampled separately. Sustained thermal limits, resume and clock control on the later seven-core image remain unqualified. |
| Battery and charging | **Device** · Battery telemetry reached Windows. CONTROL3 recorded a managed start and a temperature-guard stop 697 ms later. A later .606 run recorded a bus timeout and stale readings. | Sustained charging, reliable telemetry and watchdog behavior remain unverified. The viewer's elapsed time included time after the stop. |
| USB and audio | **Device** · The project used a UART debug path and tracked external power around connector switching. | The reviewed Windows runs establish neither general USB host or peripheral operation nor audio playback or capture. |
| Storage | **Device** · Native UFS performed reads and writes. **Reported** · HIDDEN1 showed only the Windows volume in Explorer. | Drive-letter visibility says little about individual partition attributes. Tail latency, sustained writes and crash-dump support remain open. |

## Wi-Fi from association to traffic

The BCM4375 experiments separated four events that can look identical in a connection dialog. The radio joins an access point, the host receives the first handshake message, Windows authorizes the port, and an application completes a request. Each needs its own observation.

| Driver version | Result on the phone |
| --- | --- |
| 0.90.4.16 | The chip consumed all 96 posted receive buffers. The host saw zero receive completions during the recorded join. |
| 0.90.4.17–18 | With 511 buffers posted, five completions had the shape of the first EAPOL key message. None reached the queue. On .18 the first arrived before association was recorded and the other four failed the directed-receive filter. |
| 0.90.4.19–20 | The driver registered a NetAdapterCx receive-filter callback. A subsequent run delivered a handshake message to Windows, authorized the port and processed IPv4 traffic in both directions. The tester still saw zero signal bars and intermittent connectivity. |
| 0.90.4.22–24 | Some starts failed while the previous owner still held the device. In a later .24 run, statistics requests completed and the worker continued for roughly ten minutes before it stopped. Device removal followed. |
| 0.90.4.25 | A debugger capture confirmed the loaded version, port authorization and increasing receive and transmit counters. In a separate session the tester reported web access for over ten minutes at roughly 400 Kbit/s. That session's driver identity and transfer rate were not independently measured. |

### The cost of checking the table

In a **13.106 s** window on .25, the receive count rose by 582 and the transmit count by 469. The driver spent **12.411 s** across **2,102** calls checking the private system MMU table, about **5.90 ms per call**. These durations include preemption. They cannot establish processor utilization or explain an individual browser stall.

FIX25 **0.90.4.26** kept the full 276 KiB check and changed the read width and scratch allocation. The ARM64 build, host cases and device-absent VM checks succeeded. A phone performance result for .26 is missing. The [standalone host test](../experimental/sec90-peripherals/) reproduces the candidate's table validation and concurrent access cases using synthetic memory.

## Storage measurements

CrystalDiskMark used a 16 MiB test file on the Windows volume with one pass per run. The .15 experiment repeated one read row three times on the same boot. The .16 experiment ran the default read/write set once.

| UFS build | Workload | Read MB/s | Write MB/s |
| --- | --- | ---: | ---: |
| PAYLOADNC1 .15 | SEQ1M Q8T1, median | 34.18 | — |
| IO128 .16 | SEQ1M Q8T1 | 43.95 | 26.63 |
| IO128 .16 | SEQ1M Q1T1 | 39.56 | 25.76 |
| IO128 .16 | RND4K Q32T1 | 3.35 | 3.60 |
| IO128 .16 | RND4K Q1T1 | 2.84 | 2.95 |

The three .15 reads were 34.18, 34.28 and 33.73 MB/s. For the sampled 64 KiB requests, the median of the per-run mean copy times was 856.73 µs. Guard checks took another 733.66 µs by the same measure. Background I/O could enter those samples. The single .16 run cannot establish a sustained rate or a repeatable improvement across boots. See the [measurement notes](UFS_MEASUREMENT_NOTES.md) and [earlier miniport](../experimental/sec89-2026-11-16/source/n976n-bringup/windows/sec89-ufs-perf5-prod1/N976nUfs.c).

## Failure evidence worth keeping

- **Touch and shutdown.** One TRACE1 shutdown ended in GPIO bug check `0x138` after a failed sensor read, input quarantine and a deferred clear on a masked pin. A separate 23H2 shutdown stopped with `0xA` in page-fault handling. The second capture showed inconsistent page metadata. Its origin remains unknown.
- **Touch recovery.** WARM2 .4 stopped on two different paths, a batch read with data still in the FIFO and a single read returning `NODEV`. FIX1 .5 handles the residual bytes only when the transfer status and remaining length agree. It bounds deferred recovery for the single-read case. Successful input alone cannot validate either branch.
- **Crash capture.** UFS DUMP1 passed host callback tests. A successful Windows crash dump through that path on the device remains unverified.

## Evidence index

Dates identify the underlying research records. Public links point to selected implementations and tests. The older source snapshots represent their own revisions. Raw captures, firmware and network identifiers stay outside this report.

| Record and date | Public material |
| --- | --- |
| CONTROL3 and FIX1, Nov 12–18 | [Charge controller](../experimental/sec89-2026-11-16/source/n976n-bringup/windows/sec89-charge-control3-fix1/Charge.c) · [Battery cache](../experimental/sec89-2026-11-16/source/n976n-bringup/windows/sec89-charge-control3-fix1/BatteryCache.c) |
| PAYLOADNC1, IO128, HIDDEN1 and WIN2 FIX1, Nov 20–21 | [Storage history](../experimental/sec89-2026-11-16/) · [Clock policy and test cases](../experimental/sec90-platform-2026-12-10/source/a55-control/) |
| BUTTONS1, TRACE1 and WARM2 FIX1, Nov 22–Dec 13 | [Earlier touch implementation](../experimental/sec89-2026-11-16/source/n976n-bringup/windows/sec88-touch-clockshare1/) · [GPIO callback tests](../experimental/sec90-platform-2026-12-10/source/touch-gpio/tests/PinCases.c) |
| 23H2 setup, M4 2C/4C and shutdown capture, Dec 11–12 | [Firmware architecture](ARCHITECTURE.md) · [Earlier device observations](PROGRESS.md) |
| Wi-Fi FIX16–24, Dec 12–14 | [Earlier firmware counter parser](../experimental/sec90-platform-2026-12-10/source/wifi-counters/FwCounts.inc) · [Adapter policy and tests](../experimental/sec90-peripherals/README.md#how-receive-filtering-changed) · [Readback measurements](#the-cost-of-checking-the-table) |
| Wi-Fi FIX25, Dec 14 | [Source manifest](../experimental/sec90-peripherals/manifest.json) · [95-call regression test](../experimental/sec90-peripherals/wifi-table/table.c) |
