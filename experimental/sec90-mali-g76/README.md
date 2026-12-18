# Mali-G76 on the Galaxy Note10+ 5G

**Phase 1 closed on the SM-N976N with Windows 11 23H2 ARM64 running and three interrupt paths observed.** The Exynos 9825 identified 12 shader cores. A firmware probe returned from a NOP write. The first fixed GPU memory job, `WRITE_VALUE`, reached the Windows build and simulation stage. **No N976N hardware result exists for that job or for WDDM acceleration.**

[Device evidence](EVIDENCE.md) · [Offline checks](#reproduce-the-host-tests) · [Windows build](#compile-the-windows-targets) · [File hashes](manifest.json) · [Attribution](NOTICE)

| Snapshot | What you can inspect | Strongest evidence |
| --- | --- | --- |
| [MMU6 · 0.90.1.16](source/mmu6/) | Windows power and clock checks, interrupt handling, address-space inventory and a CPU page-table model | The phone reported `PARTIAL`. Two saved reports agreed on the tested IRQ paths and the model checks. The GPU never used the test tables. |
| [Firmware branch](EVIDENCE.md#firmware-observations) | How the project separated memory reservation, observation, one NOP write and a rejected counter test | Pre-Windows diagnostic screens and subsequent Windows entry reports through FJC0. FJC1 remained untested on hardware. |
| [WV1 · 0.90.1.20](source/wv1/) | A single private AS0/JS0 job, guarded memory, bounded waits and a fail-safe hold on uncertain completion | ARM64 builds and CPU models. Actual device translation, cache visibility, retirement and recovery remain open. |

## Reproduce the host tests

From this directory, use Python 3.9 or newer and Clang with C11 support on a 64-bit little-endian Unix host. Python uses only the standard library. The sanitizer pass additionally requires the Clang AddressSanitizer and UndefinedBehaviorSanitizer runtimes. A writable temporary directory must permit local executables. The tests use mock registers and newly generated data. No device, WDK, network connection or elevated privileges are needed.

```sh
python3 -B check.py --verify-only
python3 -B check.py
python3 -B check.py --sanitize
```

Each command checks the published hashes, project settings and INF target. The two test runs compile in a temporary directory and compare the results with [the saved expectations](manifest.json). The optional `CC` environment variable selects a compiler executable.

| Test | Expected result for each build |
| --- | --- |
| [MMU6 callback harness](source/mmu6/tests/probe.c) | 30,473 scenarios, including 11,712 memory cases. Six synthetic report hashes must match. |
| [WV1 engine](source/wv1/tests/wv_test.c) | 2,262 scenarios. The model accepts 260 and rejects 2,002, including 1,669 held in quarantine. A separate 22,528 single-word mutations must fail the image check. |

MMU6 extracts the checked callback bodies and compiles them against simulated KMDF services. WV1 builds its two reference images with a [separate Python page-table walker](source/wv1/tests/legacy.py). The C model keeps CPU and device views separate until explicit synchronization. Its 1,830 injected trace failures and 43 named fault cases exercise timeouts, stale events, unexpected address spaces and mismatched results. These tests cannot establish electrical IRQ delivery or physical DMA.

With the complete repository, compare the [G76J ACPI source](../../firmware/g76j/N976nPlatformPkg/Library/PlatformBootManagerLib/AcpiBspDsdt.asl) to both [MMU6](source/mmu6/irq/Probe.h) and [WV1](source/wv1/irq/Probe.h). This optional check covers the hardware ID, cache attribute, ordered memory resources and interrupts. It checks the ASL source only.

```sh
python3 -B check.py --verify-only --acpi ../../firmware/g76j/N976nPlatformPkg/Library/PlatformBootManagerLib/AcpiBspDsdt.asl
```

## Compile the Windows targets

[MMU6 project](source/mmu6/irq/N976nMaliIrq.vcxproj) · [WV1 project](source/wv1/irq/N976nMaliIrq.vcxproj)

Both projects target `Release|ARM64`, Universal KMDF 1.15, `WindowsKernelModeDriver10.0` and SDK/WDK `10.0.28000.0`. They produce identically named drivers with different versions. Use a fresh output directory to keep the two builds separate.

1. On Windows, provide Python 3.9+, Visual Studio MSBuild with the ARM64 C++ tools, matching SDK and WDK with Visual Studio integration, and the WDK validation tools. The historical builds used native ARM64 tools and MSBuild 18.11.1.
2. Use a developer shell with `MSBuild.exe` and the matching host version of `InfVerif.exe` on `PATH`. Run from this directory. The example targets a Windows ARM64 build host.

```powershell
python -B check.py --wdk-out "$env:TEMP\n976n-g76-build"
```

The runner copies only driver build inputs to temporary workspaces, disables signing and catalog generation, and checks the unsigned PE32+ architecture and section permissions. It runs `InfVerif /w` against the matching INF and linked file. Each output directory contains the unsigned SYS, PDB and MAP. `--host-arch x64` selects x64 tools for cross-compilation. That configuration is untested here.

**Coverage.** The original ARM64 builds passed INF validation. The source input hashes for both projects match those builds. During publication, both offline host suites ran at `-O2` and with ASan + UBSan. The PE checks passed against the two original unsigned outputs. The new Windows build wrapper has not run on Windows. Tool versions, paths and debug information can affect the output hashes.

## Where to read the code

- [MMU6 KMDF binding](source/mmu6/irq/N976nMaliIrq.c) connects the interrupt callbacks. [Probe.c](source/mmu6/irq/Probe.c) tracks status and ownership. [Memory.h](source/mmu6/irq/Memory.h) models the address-space lifecycle on the CPU.
- [WV1 power checks](source/wv1/irq/Probe.c) run around the [private transaction engine](source/wv1/irq/WvEngine.h). [Memory.h](source/wv1/irq/Memory.h) manages the buffer and ties admission, fault handling and release to the Windows device lifecycle. [Wv.h](source/wv1/irq/Wv.h) defines the report.
- Both projects use the G76J `N97G0004` contract. WV1 additionally checks a prior MMU6 report and session state at runtime. The public host tests require neither that report nor a Windows installation. The build includes INF source metadata only. Deployment, trust configuration and runtime prerequisites are outside this snapshot.

The [license notes](NOTICE) distinguish the GPL driver and tests from the MIT clock helpers. The source tree retains the [MMU6](source/mmu6/irq/NOTICE) and [WV1](source/wv1/irq/NOTICE) development notices.
