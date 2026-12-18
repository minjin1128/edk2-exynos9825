# Build the HIDDEN1 boot disk driver

[Source and licenses](../../../experimental/sec90-storage/) · [Volume checks](../../../experimental/sec90-storage/source/N976nUfsScope.c) · [INF](N976nUfs.inf) · [Project](N976nUfs.vcxproj) · [Windows image preparation](../../windows/)

The SM-N976N Storport miniport binds to `ACPI\NNUF0078`. Windows needs its boot-start service before it can mount the operating system volume. Build **one private copy for your own pair of filesystems**. The driver checks the 4 KiB sectors, volume identities, fixed partition boundaries and firmware handoff. A package built for another FAT32 or NTFS volume can leave Windows unable to boot.

## Generate the private source tree

Run these commands from the repository root. Use a fresh output directory outside the checkout. The example assumes the Windows base and media steps have already completed. Supply the two 4 KiB NTFS sector files from the same unmodified base.

```powershell
$base = 'D:\N976N\base'
$media = 'D:\N976N\media'
$source = 'D:\N976N\storage-source'
$packages = 'D:\N976N\packages'
$inputs = @('--system', "$media\SYSTEM.img", '--ntfs-primary', "$base\ntfs-primary.bin", '--ntfs-backup', "$base\ntfs-backup.bin")
python -B device/drivers/storage/prepare.py @inputs --out $source
if ($LASTEXITCODE) { throw 'Storage preparation failed' }
python -B device/drivers/storage/prepare.py @inputs --verify $source
if ($LASTEXITCODE) { throw 'Volume binding failed' }
```

[prepare.py](prepare.py) verifies the published HIDDEN1 source inventory, copies the 18 driver files with two license notices and adds the INF and WDK project. It then generates two headers and writes `storage-inputs.json` last. An incomplete directory should be set aside. Use a new directory for another attempt.

| Generated file | Input | Fields bound to the driver |
| --- | --- | --- |
| `N976nUfsSystem.h` | 1 GiB raw FAT32 SYSTEM.img, sectors 0 and 6 | Fixed geometry and matching 32-bit volume ID |
| `N976nUfsNtfsExpected.h` | Primary and backup sectors of the 64 GiB NTFS volume | BPB bytes 3 through 79, including serial, MFT and mirror cluster numbers |

The generated NTFS array contains zeroes at offsets 0 through 2 and stops before the checksum and executable boot code. The SHA-256 receipt covers all 24 build inputs. Using `--verify` without the three media arguments checks only the source inventory and receipt. A full check regenerates the header bytes from the supplied volumes and compares them as well. Keep these generated inputs, credentials, images, receipts and driver packages private.

### Supported layout

The published configuration uses the following physical LUN 0 layout in **4096-byte logical blocks**. The admitted Windows volumes cover only the beginning of each partition.

| Partition | Start LBA | Partition blocks | Admitted volume blocks |
| --- | ---: | ---: | ---: |
| SYSTEM | `0x17A00` | `0x182400` | `0x40000` |
| USERDATA | `0x222200` | `0x3972800` | `0x1000000` |

The FAT32 profile has one sector per cluster, 32 reserved sectors, two 256-sector FATs and root cluster 2. NTFS has 4096-byte clusters and a BPB sector count of `0xFFFFFF`. Generating the headers validates files only. The miniport checks the physical GPT separately. A different partition map, model or firmware handoff is outside this profile.

## Build, sign and service

Use the [driver build wrapper](../) on Windows with the ARM64 MSVC tools and WDK. The project targets `Release|ARM64`, `WindowsKernelModeDriver10.0` and kit `10.0.28000.0`. Its MSBuild target runs `armasm64.exe` for the non-cacheable memory helpers, links the object and `storport.lib`, and leaves signing to the wrapper. An explicit `ArmAsm64Exe` MSBuild property can select the assembler in a nonstandard installation.

```powershell
python -B device/drivers/build.py --storage-source $source --out $packages
if ($LASTEXITCODE) { throw 'Driver package build failed' }
```

For a storage-only build, append `--storage-only`. The storage directory should contain `N976nUfs.inf`, `N976nUfs.sys` and `n976nufs.cat` for version `0.89.2.18`. Keep the matching public certificate with the packages.

Use [offline servicing](../../windows/Install-Offline.ps1) on the Windows image derived from the same base. Check that the published package is boot critical, the selected service is `N976nUfs` with start 0, type 1 and group `SCSI Miniport`, and the selected DriverStore SYS hash matches the signed build. Loading the driver into a maintenance environment alone leaves the installed image unchanged.

If either volume is reformatted or replaced, regenerate the headers, rebuild, sign and service the image again. Preserve the previously working BOOT, SYSTEM, Windows image, package and recovery materials together. Stop on a mismatch. These steps do not access the phone or establish that a new set boots.

## Check on a host

```sh
python3 -B device/drivers/storage/test_prepare.py
python3 -B experimental/sec90-storage/tools/reproduce.py
```

The first suite uses synthetic sparse files, exercises the CLI and rejects changed inputs, malformed geometry and inconsistent backups. On a POSIX host with `cc` it also compiles seven production C modules and checks both volume-admission functions. The second suite exercises the projected GPT view and selected transport contracts. Neither suite runs the Windows driver, accesses hardware or verifies an ARM64 WDK build.

## Origin

The INF and project come from the SM-N976N SEC89 PERF5 PROD1 HIDDEN1 release. The public project adds an assembly step that previously ran separately. The public build helpers and test harness use the [repository MIT license](../../../LICENSE). Driver files retain their [individual terms](../../../experimental/sec90-storage/manifest.json) and [notices](../../../NOTICE). Supply Windows, compiler tools, signing material and volume-specific data locally.
