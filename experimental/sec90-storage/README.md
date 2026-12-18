# Windows storage • HIDDEN1 0.89.2.18

[Source](source/) · [Host fixture](tools/fixture.c) · [File inventory](manifest.json) · [Earlier SEC89 baseline](../sec89-2026-11-16/)

HIDDEN1 is the SM-N976N Windows UFS miniport revision that kept Android partitions out of Explorer while retaining a Windows system volume. The change happens in the **read buffer**. Firmware and other operating systems still see the physical GPT. Existing bounds on Windows writes remain a separate part of the driver.

On November 21, 2026, the user reported that the installation passed and only `C:` appeared in Explorer after returning to full Windows. That report did not include per-partition attribute readback or a physical rollback test. The December 23H2 migration also retained a HIDDEN1 maintenance path. These milestones describe specific builds and observations.

## Replay the read view on a host

Use Python 3.9+ and a C11 compiler on a 64-bit little-endian Unix host. From the repository root, run either or both commands.

```sh
python3 -B experimental/sec90-storage/tools/reproduce.py
python3 -B experimental/sec90-storage/tools/reproduce.py --cc clang --sanitize
```

The first builds at `-O2`. The second requires Clang's AddressSanitizer and UndefinedBehaviorSanitizer runtimes. Both commands passed on macOS with Apple Clang 21 and Python 3.15. They require no device, disk image, Windows SDK or network access. The [runner](tools/reproduce.py) checks the manifest and compiles four unchanged C files in a temporary directory.

```text
Both GPT copies match. Hidden entries: 32
Both GPT copies match. Hidden entries: 31
PASS: metadata drift, write bounds, FUA and flush plans, lease ranges, 704 copy cases
```

The second count is intentional. One partition has a different name in the second input. The driver must leave its attributes unchanged.

1. Python constructs two synthetic GPT headers and two matching 128-entry arrays in memory. Only ten 4 KiB blocks are needed. The partition rules come from the model-specific source table. The test supplies its own system and data volumes.
2. The C fixture feeds those blocks to the production capture and seal functions. It checks that a damaged backup prevents sealing and that a later mismatch rejects the entire request before any earlier block can change.
3. Single-block and five-block reads must agree. Python computes the expected result separately using the standard library CRC-32 and compares all 40,960 bytes, including both headers and every untouched field.
4. Additional cases cover write requests ending at and crossing each synthetic boundary, force-unit-access (FUA) and flush plans, the allowed payload mapping, and scalar receive copies across alignments and lengths up to 128 KiB.

## Where the behavior lives

| Source | Contract | Coverage here |
| --- | --- | --- |
| [GptVolumeView](source/N976nGptVolumeView.c) | Verify reciprocal 4Kn headers, matching arrays and a bounded USERDATA view. Set attribute bit 62 only for exact Android matches. Update both CRCs in the returned view. | Capture, seal, drift rejection and projection |
| [UfsScsi](source/N976nUfsScsi.c) | Classify a bounded request and determine whether a flush is required. | Command plans only |
| [UfsLease](source/N976nUfsLease.c) and [handoff ABI](source/N976nUfsHandoff.h) | Validate the firmware handoff and disjoint private DMA regions. | Payload resource bounds |
| [UfsCore](source/N976nUfsCore.c) and [ARM64 helpers](source/N976nNcRanges.asm) | Guard request and payload buffers, track completion and retire transfers. | C receive-copy path only |
| [Storport miniport](source/N976nUfs.c), [scope](source/N976nUfsScope.c) and [GPT parser](source/N976nUfsGpt.c) | Own the adapter lifecycle and admit specific FAT and NTFS volume extents before I/O. | Source inspection only |

The release omits the two media-specific headers, original FAT and NTFS sectors, partition captures, installers, signing inputs and Windows binaries. The runner supplies four artificial bounds for the host build. They cannot satisfy the miniport's volume admission dependencies. No physical I/O, DMA, write persistence, boot, driver installation or Windows drive-letter assignment is tested here. Hiding a drive letter provides no access control.

## Origin and licensing

The 18 original source files in [source](source/) retain their HIDDEN1 bytes and file-level SPDX notices. The firmware lease and handoff files use MIT. The remaining driver files use BSD-2-Clause-Patent. See the [TianoCore notice](source/LICENSE-BSD-Patent.txt), [NTDEV notice](source/LICENSE-NTDEV.txt), [repository notices](../../NOTICE) and [MIT license](../../LICENSE). The host runner and fixture were written for this public snapshot under MIT. The [manifest](manifest.json) records the source revision, file sizes, SHA-256 digests and individual terms.
