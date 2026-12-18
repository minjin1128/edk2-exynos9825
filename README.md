# Windows on Arm for the Galaxy Note10+ 5G

**English** · [한국어](README.ko.md)　 | 　[Reproduce](docs/REPRODUCE.md) · [Phase 1 log](docs/PHASE-1.md) · [Device results](docs/PLATFORM.md)

![Exynos 9825. Three A55, two A75 and two M4 processors in the Windows 11 23H2 experiment. Illustrated screen.](docs/assets/phase-one.svg)

**Phase 1 is closed.** A Samsung **SM-N976N** running experimental EDK II firmware reached the Windows 11 23H2 ARM64 desktop with **seven logical processors**. We observed three scheduling classes, native UFS I/O, touch input and Wi-Fi traffic across several boots. The first Mali-G76 memory job remains unverified on the phone.

**Starting with stock Android?** Read [from a locked SM-N976N to Windows and back](device/stock/) before unlocking. See the [operator reference](device/stock/OPERATIONS.md) for backup checks, a file-only GPT rehearsal, transfer order and recovery at each boundary. The full round trip has not been tested on hardware.

**Building for a phone?** Start with the [SM-N976N device guide](device/) · [한국어 실기 재현](device/README.ko.md). Supply your own Windows and d2x boot media. Build BOOT.tar, SYSTEM and USERDATA, install the volume-bound ARM64 drivers offline, and verify the matched set. Review the [validation limits](device/VALIDATION.md) before using the results.

The quick checks below work without Windows or a phone. The research ELF omits the boot files and volume identity. **Never flash the research ELF.**

## Start here

```sh
git clone https://github.com/minjin1128/edk2-exynos9825.git
cd edk2-exynos9825
python3 -B reproduce.py --quick
```

The quick check uses Python 3.10+ and its standard library. To build the seven-processor ACPI tables and run the CPU, storage, wireless and GPU models, add Clang and the pinned EDK II headers.

```sh
git submodule update --init external/edk2
python3 -B reproduce.py
```

[Full Ubuntu 22.04 recipe](docs/REPRODUCE.md) · [G76J firmware build](firmware/g76j/) · [CI runs](https://github.com/minjin1128/edk2-exynos9825/actions/workflows/reproduce.yml)

## What ran on the phone?

| Area | Strongest observation | Boundary |
| --- | --- | --- |
| [Boot and display](docs/PHASE-1.md) | Windows PE desktop on October 20, then installed Windows with inherited framebuffer output | No accelerated desktop claim |
| [CPU and ACPI](experimental/sec90-windows-23h2/) | Windows used 3 × A55, 2 × M4 and 2 × A75 in physical order `0 2 3 6 7 4 5` | CPU1 omitted. Seven cores verified on the tested 23H2 configuration |
| [Storage](experimental/sec90-storage/) | Windows native UFS read and write, then a restricted disk view in HIDDEN1 | Synthetic disk tests cover selected paths only |
| [Touch, keys and power](docs/PLATFORM.md) | HID input, volume buttons, battery telemetry and a controlled A55 clock transition | Shutdown, charging and long-term behavior remain experimental |
| [BCM4375 Wi-Fi](experimental/sec90-peripherals/) | Authorized port and two-way traffic on .4.25. Tester also reported web access | Stability and .4.26 performance unconfirmed |
| [Mali-G76](experimental/sec90-mali-g76/) | Power, counters and diagnostic interrupts. Firmware returned from a NOP write | WV1 `WRITE_VALUE` reached local builds and models only. No WDDM acceleration |

## Choose the right source tree

| Goal | Start with |
| --- | --- |
| **Rebuild the latest Windows research configuration** | [G76J source and entry](firmware/g76j/) · [tests and expected outputs](docs/REPRODUCE.md) |
| Understand why CPU order mattered | [23H2 observations](experimental/sec90-windows-23h2/observations.md) · [earlier ISA comparison](experimental/sec90-2026-12-10/) |
| Trace the platform evolution | [SEC89](experimental/sec89-2026-11-16/) · [December 10 platform snapshot](experimental/sec90-platform-2026-12-10/) · [UFS timing notes](docs/UFS_MEASUREMENT_NOTES.md) |
| Revisit the original **SEC68** WinPE milestone | Root [platform](N976nPlatformPkg/), [entry](entry/) and [tools](tools/) · [architecture](docs/ARCHITECTURE.md) · [build](docs/BUILDING.md) · [validation](docs/VALIDATION.md) |

The root SEC68 and later G76J builds have different CPU, storage and media contracts. Keep each tree with its matching instructions. The [phase log](docs/PHASE-1.md) explains how the later NVOB firmware probes relate to G76J.

## Credits and licenses

The project draws on [TianoCore EDK II](https://github.com/tianocore/edk2/tree/870158586f14dbf9d57e312ea6ea87141a1b0699), [NTDEV’s Exynos 9810 port](https://github.com/ntdevlabs/exynos9810-woa/tree/6e2cacf15f6b99b198ed12ad242da69eb2259bac), Mu-Silicium, Samsung open-source releases and Exynos Windows driver work. See [Origins](docs/ORIGINS.md) and [NOTICE](NOTICE).

The [MIT license](LICENSE) covers the original root tools and documentation. Components retain their own licenses, including GPL, BSD-2-Clause-Patent and Mbed TLS terms. Microsoft and Samsung proprietary binaries, personal data, signing material and private recovery images are excluded. This is an independent research project.
