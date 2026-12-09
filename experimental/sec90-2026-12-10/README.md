# SM-N976N secondary cores and Windows ARM64

On the Exynos 9825, Windows 11 ARM64 build 28000.3231 ran on **four Cortex-A55 and two Cortex-A75 cores** with the .4.16 firmware. BOOT-only diagnostics then started the first Samsung M4, targeted it individually with a GICv2 interrupt, and tested an instruction used during Windows secondary-core initialization. Of the five Windows builds examined, **23H2 is the only one in which that initialization path avoids the instruction that faults on the M4**. Its Windows boot and stability on the M4 remain untested.

## Device observations

| Trial | Observed on the SM-N976N | Scope |
| --- | --- | --- |
| .4.16 Windows baseline | Six active logical processors. Both A75 mailboxes accepted the OS handoff. A pinned thread ran on each A75. The shared CPUCL1 PLL and Windows each reported 1,222 MHz for four samples before, during and after the two individual loads. | Four clock samples establish the observed frequency. They do not characterize DVFS under all workloads. |
| CPU6 entry | Physical CPU6 entered EL1 with MIDR `0x531F0030` and MPIDR `0x80000100`. CPU1 reported MPIDR `0x81000100`. Both have affinity `0x100` when MT and other non-affinity bits are removed. | BOOT-only. The Linux/DT CPU selector for the M4 is also `0x100`. These identifiers serve different purposes. |
| GIC/SGI dev2 | CPU0–6 reported independent GICv2 target masks `01/02/04/08/10/20/40` in one boot. SGI 5 reached only CPU1 and SGI 6 only CPU6. All six APs acknowledged fence SGI 7 in both rounds. | Bounded delivery test, two rounds, sender CPU0. |
| Windows six-core control | Physically selected CPU0,2,3,4,5,6, omitting CPU1 and its GICC record. The user observed the Windows progress ring freeze. | No kernel debugger, dump or faulting Windows PC was available in that boot. |
| BOOTDIAG1/2 | CPU4 and CPU6 each accepted the diagnostic mailbox (`574A`) and independently recorded arrival (`4152`). With the same aligned sentinel, CPU4 read `0x76543210` using `LDAPR W8,[X8]`. CPU6 took the undefined instruction exception, ESR `0x02000000`. | Physical validation of this encoding. The Windows path below is static evidence. |
| BOOTDIAG2 low-RAM check | CPU0 and CPU4 translated the same page. The reported shareability was Inner Shareable on CPU0 and Outer Shareable on CPU4. The diagnostic required Inner Shareable and stopped on CPU4. | The M4 low-RAM exchange and the high-RAM exchange did not execute. The cause of the shareability difference and intercluster cache coherency remain open. |

The instruction result agrees with the measured `ID_AA64ISAR1_EL1.LRCPC` values of 1 on A55/A75 and 0 on M4. The targeted interrupts and mailbox observations establish that the M4 can run firmware and receive work before Windows. They do not locate the PC of the earlier Windows freeze.

## Windows build comparison

Counts are raw basic LDAPR-family encodings in `ntoskrnl.exe` and `storport.sys`, respectively. An aligned word in an executable section can be data. Normal-path reachability is a separate finding.

| Windows release | OS build | Component version | Kernel / Storport | Normal secondary-core initialization |
| --- | --- | --- | ---: | --- |
| 23H2 | 22631.7711 | 22621.7699 | 1 / 0 | The sole basic LDAPR match is a literal constant. The corresponding initialization load uses LDR followed by DMB ISH. The exported stall routine uses LDAR. |
| 24H2 | 26100.10248 | 26100.10247 | 3,430 / 998 | Reaching the normal return of `KiInitializeKernel` requires LDAPR at RVA `0xab9264`. |
| 25H2 | 26200.10248 | 26100.10247 | 3,430 / 998 | Same two component hashes and initialization path as 24H2. |
| 26H2 | 26300.10248 | 26100.10247 | 3,430 / 998 | Same two component hashes and initialization path as 24H2. |
| 26H1 | 28000.3231 | 28000.3231 | 4,120 / 942 | The same instruction is required at RVA `0xb28a4c`. |

For the sampled 24H2, 25H2 and 26H2 updates, 8,755 UUP manifest entries shared the same names, sizes and SHA-1. The three manifests selected the same KB5135568 cumulative-update payload. The kernel and Storport for 23H2 came from KB5131097. The four reconstructed PE files matched the byte lengths and SHA-256 digests in the update indexes. The original 26H1 pair was independently identified by hash. [Component identities, RSDS, dynamic relocation table records and family counts](evidence/windows-images.json)

The 26100 and 28000 kernels' 128-bit feature comparison produced the same value on the three sampled cores. Neither kernel's dynamic relocation table replaces the required AP instruction. For 23H2, the matching public kernel PDB was unavailable. The AP path was identified through the PE entry point, direct calls and unwind ranges. Two per-processor values in a separate 0x3E check, an unmeasured AFR0 input to a 0x5D check, and other boot drivers remain open. The five verdicts apply to the component hashes in the evidence file.

## Source and reproduction

| Source | Purpose |
| --- | --- |
| [A75 entry](source/n976n-bringup/references/sec90-a75-smp1/), [A75 BSP probe](source/n976n-bringup/references/sec90-a75-cpu4-fix14/), [Windows observer](source/n976n-bringup/references/sec90-a75-win-fix15/) | CPU selector, legacy CPU_ON entry, pinned threads and read-only clock observation |
| [M4 entry](source/n976n-bringup/references/sec90-m4-cpu6-entry/), [GIC/SGI dev2](source/n976n-bringup/references/sec90-m4-gic-sgi-dev2/) | CPU identification, GIC targeting, SGI and fence evidence |
| [Six-core control](source/n976n-bringup/references/sec90-m4-win6-ctrl1/), [parking ABI](source/n976n-bringup/edk2/sec88-topo1-bat2/N976nPlatformPkg/Include/N976nA55Entry.h) | CPU1 exclusion, M4 parking, ACPI observation and the six-core handoff |
| [BOOTDIAG2](source/n976n-bringup/references/sec90-m4-bootdiag2/) | Arrival witnesses, bounded translation checks, instruction and exception observations |
| [Host scanner](tools/scan_isa.py), [delta reader source](source/n976n-bringup/references/sec90-m4-windows-isa-compare/recovery.cs) | Reproduce static instruction counts from locally held Windows files and inspect the original empty-baseline delta decoder |

To repeat a scan on macOS with Python 3 and Apple LLVM, place the matching `ntoskrnl.exe` and `storport.sys` in a local directory. Run the following from this snapshot, substituting that directory and the **component version** from the table. The scanner verifies the input hashes and emits aggregate JSON to stdout.

```sh
python3 tools/scan_isa.py 22621.7699 /path/to/components
```

The scanner checks decoder output against the original little-endian words and rejects a partial section scan. It counts optional ISA families and reports unknown words. It does not infer reachability from counts. The portable scanner is adapted from the two project audit scripts and uses the same methods on these pinned binaries. The [manifest](manifest.json) gives the SHA-256 and paths of the byte-preserved sources. Original SPDX and copyright notices are retained. See the project's [license](../../LICENSE) and [upstream notices](../../NOTICE).

For this publication the portable scanner was run against all six original PE inputs. Its file hashes, decoded word totals, section and family counts, RSDS and dynamic relocation table summaries matched the archived results for every file. All 37 preserved source files matched their origin bytes. The five production AP assembly sources (A75, M4 entry, GIC/SGI, six-core parking and BOOTDIAG2) assembled with Clang for AArch64. These checks did not link a firmware image or execute on the device.

The platform sources are selected from different historical candidates. The complete staged EDK2 platform, generated AP-image and ownership headers, fixture inputs and vendor/Windows components are external to this snapshot. A firmware build from the public subset has not been verified. This is a source and evidence publication. The root [SEC68 build](../../docs/BUILDING.md) retains its separate contracts.
