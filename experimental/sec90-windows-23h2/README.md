# Windows 11 23H2 on seven Exynos 9825 cores

[Platform source](../../firmware/g76j/N976nPlatformPkg/) · [Hardware observations](observations.md) · [December 10 experiments](../sec90-2026-12-10/) · [File inventory](manifest.json)

Windows 11 ARM64 ran on the SM-N976N with **three Cortex-A55 cores, both Samsung M4 cores and both Cortex-A75 cores**. Threads pinned to all seven logical processors ran successfully. A later kernel observation matched all seven processors to firmware records by affinity and model. The final G76J CPU code preserves the order used in those measurements.

This example rebuilds the ACPI processor tables from the G76J source, checks the ARM64 secondary entry code and compares the resulting topology with published observations. It runs offline once the EDK II headers are present. No phone, Windows files, signing material or running firmware are needed.

## Reproduce from the repository root

Use a 64-bit little-endian host with Python 3.9 or newer, a C11 compiler and Clang with the AArch64 assembler. The Git submodule supplies the headers at the pinned revision. The host checks passed on macOS with Python 3.15 and Apple Clang 21.

```sh
git submodule update --init external/edk2
python3 -B experimental/sec90-windows-23h2/tools/reproduce.py --clang clang
```

Expected output

```text
G76J source and ASL match. 7 CPU nodes, 6 GPU windows, 3 interrupts.
AP entry matches. 848 bytes, config at 792, no text relocations.
C fixture passed. 5 rejection cases, MADT 642 bytes, PPTT 196 bytes.
GIC interfaces: 0 2 3 6 7 4 5
HAL 7/7, predicted class fields 42/42. PLL outputs (MHz): A55 1053, A75 1222, M4 1378
```

Omit `--clang clang` to skip only the cross-assembly check. Use `--cc clang` to select the host compiler or `--edk2 PATH` for an existing checkout at `870158586f14dbf9d57e312ea6ea87141a1b0699`. The default run keeps intermediate files in temporary storage. To inspect the two tables, supply a **new** output directory.

```sh
python3 -B experimental/sec90-windows-23h2/tools/reproduce.py --out g76j-tables
```

| Output | Size | SHA-256 |
| --- | ---: | --- |
| `madt.bin` | 642 B | `35c8829e211e634c14db47c389ad408bdd76ceb135d616b7919248cbc95ef4ab` |
| `pptt.bin` | 196 B | `98d0ca2ab516ce4e928506ae9137f9c4f0997f16d71306e1e1855b982ea94312` |

The outputs use **synthetic parking addresses**. They reproduce the host test bytes. Never install these tables. The firmware allocates its own mailboxes and validates live processor reports before publication.

Run the seven [comparison tests](tools/test_reproduce.py) to see how the checker handles reordered observations, duplicate affinities, misidentified processors, class drift, clock inconsistencies and swapped GPU windows. These tests use only Python and the checked-in platform files.

```sh
python3 -B experimental/sec90-windows-23h2/tools/test_reproduce.py
```

For the full platform build, see the separate [G76J firmware builder](../../firmware/g76j/build.py).

## Follow one processor through the handoff

The first M4 takes selector `0x100`. Its observed affinity is also `0x100`, but the interrupt controller calls it interface 6. Its position in this boot configuration yields ACPI UID 3. Windows assigned LP 3 in the measured session. The software checks these identities separately.

| Windows LP | ACPI UID | Physical CPU / GIC interface | Core | DT selector | Affinity | GICC class |
| ---: | ---: | ---: | --- | ---: | ---: | ---: |
| 0 | 0 | 0 | A55 | 0 | `0x000` | 0 |
| 1 | 1 | 2 | A55 | 2 | `0x200` | 0 |
| 2 | 2 | 3 | A55 | 3 | `0x300` | 0 |
| 3 | 3 | 6 | M4 | `0x100` | `0x100` | 2 |
| 4 | 4 | 7 | M4 | `0x101` | `0x101` | 2 |
| 5 | 5 | 4 | A75 | 4 | `0x400` | 1 |
| 6 | 6 | 5 | A75 | 5 | `0x500` | 1 |

**Why seven?** Physical CPU1 and CPU6 both produced affinity `0x100` after masking non-affinity bits in the [earlier entry experiment](../sec90-2026-12-10/). They had distinct interrupt targets. Publishing both would violate the unique-affinity check in this ACPI implementation. G76J retains all eight device-tree selectors in the admitted inventory and leaves physical CPU1 out of the published set. The namespace still has a `CPU1` node because it names **UID 1**, which here maps to physical CPU2.

## What the checks exercise

| Layer | Inputs and checks |
| --- | --- |
| Firmware identity | [G76J fixture](evidence/g76j.json) pins nine source digests. The script checks the CPU namespace and ordered G76M memory and interrupt resources in the [ASL](../../firmware/g76j/N976nPlatformPkg/Library/PlatformBootManagerLib/AcpiBspDsdt.asl). The G76J boot profile exposes the G76M device with hardware ID `N97G0004`. |
| AP entry | [entry.py](tools/entry.py) cross-assembles the unmodified [A55Entry.S](../../firmware/g76j/N976nPlatformPkg/Library/PlatformBootManagerLib/A55Entry.S) and checks the ELF symbols, relocation state and SHA-256 of the complete code and configuration block. It never executes the stub. |
| ACPI publication | [reproduce.py](tools/reproduce.py) compiles [AcpiPlatform.c](../../firmware/g76j/N976nPlatformPkg/Library/PlatformBootManagerLib/AcpiPlatform.c) and extracts the identity table, witness check and publication function from [A55Probe.c](../../firmware/g76j/N976nPlatformPkg/Library/PlatformBootManagerLib/A55Probe.c). [topology.c](tools/topology.c) supplies synthetic reports and models the memory checks. Missing APs, incomplete parking, a wrong M4 model, a selector mix-up and duplicate affinity must all be rejected. |
| Kernel classes | [Windows data](evidence/windows.json) separates the original KD1 sample, a prediction for three classes, and the HETERO2 hardware sample. The script joins each CPU by masked affinity and model and compares six recorded fields per processor with the earlier prediction. |
| Clock arithmetic | [Clock data](evidence/clocks.json) comes from a separate stop. The script decodes each recorded PLL control word, calculates the output and checks all seven Windows MHz fields. |

The fixture covers table construction and field comparisons. It omits EL1 execution, memory attribute changes, ACPI method execution, an OS boot and live scheduler behavior. See [observations and limits](observations.md) for what happened on the phone.

Original host tools and documentation are available under the [MIT license](../../LICENSE). The [repository notices](../../NOTICE) cover external projects. EDK II headers retain their upstream terms. Only normalized observations are included here. Windows components, private captures, crash dumps and boot media are excluded.
