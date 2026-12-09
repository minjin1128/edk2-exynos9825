# EDK2 for Exynos 9825 — SM-N976N

Experimental ARM64 UEFI firmware for the **Samsung Galaxy Note10+ 5G, SM-N976N
(Exynos 9825)**. The original SEC68 development candidate reached a **physical
Windows PE desktop on 2026-10-20**.

The root tree preserves the independently documented SEC68 build. Source-only
research snapshots cover [SEC89 platform development](experimental/sec89-2026-11-16/README.md),
[SEC90 platform and driver work](experimental/sec90-platform-2026-12-10/README.md),
and [SEC90 Cortex-A75, Samsung M4 and Windows ARM64 compatibility](experimental/sec90-2026-12-10/README.md).

Later firmware ran Windows on four A55 and two A75 cores. BOOT diagnostics on
the first M4 confirmed independent GIC targeting and a missing instruction
required by the tested 24H2, 25H2, 26H2 and 26H1 kernels. The sampled 23H2
kernel remains a candidate for further study. The [device observations and
five-build comparison](experimental/sec90-2026-12-10/README.md#windows-build-comparison)
distinguish Windows, firmware-only and host evidence.

## Status

The table describes the supported root **SEC68** snapshot. The newer
[SEC89 source tree](experimental/sec89-2026-11-16/README.md) separately preserves
the current PROD1 baseline and the physically untested TRACE1 candidate. Later
Full Windows/four-CPU/input observations and unresolved regressions are described
in the dated [progress note](docs/PROGRESS.md).

| Area | Scope |
| --- | --- |
| UEFI / display | EDK2 DXE/BDS, inherited framebuffer GOP and console |
| Storage | Bounded, authenticated **read-only** UFS/SYSTEM FAT access before OS handoff |
| RAM | Existing low heap/private DMA and one admitted 2GiB high bank; not all device RAM |
| ACPI | N976N-specific MADT/GTDT, BSP-only CPU publication |
| Windows PE | Original SEC68 candidate: physical user-mode and desktop entry confirmed |
| Input / reliability | Usable touch/input, desktop responsiveness and long-term stability unverified |
| Public rebuild | Build/static-check status is recorded separately in [validation](docs/VALIDATION.md) |

UEFI storage access is **not a Windows storage driver**. This is not a complete
Windows installation, a universal Exynos port or a SystemReady compliance claim.
The later touch diagnostic is not included in this SEC68 snapshot.

## Build the SEC68 root snapshot

Start with [BUILDING.md](docs/BUILDING.md). The current build path is macOS with
an existing OrbStack Ubuntu machine, using isolated RAM scratch/staging. The
upstream EDK2 revision is pinned. There is no automatic dependency installation,
phone access or flashing.

**Windows binaries, fonts, BCD, the reference SYSTEM FAT and Android boot
template are not redistributed.** This first snapshot supports the exact
reference input identities in [reference-inputs.json](config/reference-inputs.json),
not arbitrary ISO/WIM files. The public seal preparer can independently validate
an already available exact FAT and generate its authentication inputs locally;
private experiment receipts are not required.

## Source map

| Path | Purpose |
| --- | --- |
| [N976nPlatformPkg](N976nPlatformPkg/) | SEC adapter, GOP, boot policy, memory, UFS/FAT and ACPI integration |
| [entry](entry/) | Android ARM64 Image entry, offline-mapped SEC PE and audited ELF wrapper |
| [tools](tools/) | Pinned-input admission, isolated build, PE/ELF/FV checks and offline boot packaging |
| [patches](patches/) | Exact-hash-guarded upstream overlay preserving non-executable code staging |
| [tests](tests/) | SEC68 public input-contract and refusal-path tests |
| [SEC89 sources](experimental/sec89-2026-11-16/README.md) | Later development source snapshot, dependencies, omissions and licenses |
| [UFS measurement notes](docs/UFS_MEASUREMENT_NOTES.md) | Timing boundaries, sampling limits and deferred concurrency lessons |
| [ARCHITECTURE.md](docs/ARCHITECTURE.md) | Execution flow, trust boundaries and reference structure |

## Origins and licenses

The primary platform reference is [NTDEV's Exynos 9810 port](https://github.com/ntdevlabs/exynos9810-woa/tree/6e2cacf15f6b99b198ed12ad242da69eb2259bac),
with upstream [EDK2](https://github.com/tianocore/edk2/tree/870158586f14dbf9d57e312ea6ea87141a1b0699)
and Mu-Silicium structure informing the N976N adaptation. Reference hardware
behavior is not N976N hardware evidence.

Original SEC68 publication code/tools and documentation use [MIT](LICENSE).
The SEC89 source snapshot retains its own [original license context](experimental/sec89-2026-11-16/LICENSES.md),
including GPL, BSD-2-Clause-Patent, MIT and dual-licensed Mbed TLS notices.
It is not blanket-relicensed as MIT. See [NOTICE](NOTICE) and
[ORIGINS.md](docs/ORIGINS.md). No Microsoft or Samsung binary license is granted.
