# Windows 11 ARM64 for the SM-N976N

Build a private Windows volume in two passes. The first creates a fresh NTFS identity and an EFI tree. The second installs a locally built storage driver that recognizes this exact NTFS volume and its paired SYSTEM image. Keep the two passes together. Formatting again changes the volume identity.

## Inputs

- Supply your own licensed Windows 11 23H2 ARM64 media. The recorded installation used build **22631.7714**, Korean Pro, index **3**. Check [profile.json](../profile.json) for the exact installation WIM, EFI and setup file hashes. A different release or language needs a separately validated profile.
- Use a dedicated Windows ARM64 build environment with an elevated, native Windows PowerShell 5.1 session, Storage and DISM modules, and two free drive letters. Keep scratch on a local NTFS volume outside the checkout. Allow at least 40 GiB for initial construction and a second copy of the base VHDX for servicing. Allow additional servicing space of 72 GiB for regular export, 34 GiB for sparse export, or 2 GiB for preflight only. More space is needed for the checkout, toolchains and other build outputs.
- Keep all images, package folders, logs and certificates private. Use only media and development builds you trust. The generated Windows loader enables test signing. The offline Windows installation trusts the build certificate. This configuration is for development.

Run the examples from the repository root. Set `$Media` to the mounted media or extracted ISO directory and `$Work` to an existing private NTFS parent. Each named output directory must be new.

## 1. Apply Windows and create the BCD

~~~powershell
$Base = Join-Path $Work 'base'
$Wim = Join-Path $Media 'sources\install.wim'
.\device\windows\New-Base.ps1 -InstallWim $Wim -Out $Base -SerialKd
~~~

[New-Base.ps1](New-Base.ps1) checks the WIM hash and index. It creates temporary **file-backed 4Kn VHDX** disks. It initializes GPT and formats partitions only on those new virtual disks. The Windows partition starts at byte 9,162,457,088 and covers 64 GiB. The ESP is a separate scratch partition. The scripts accept no target disk number or existing Windows drive letter.

The tool runs the applied image's BCDBoot with an explicit ESP and offline mode. This avoids the alternate EFI_EX manager seen in an earlier attempt. It compares the primary and fallback loaders, removes transient resume links, and sets both loader devices to locate the file `N976N23H2.ID` in the NTFS root. The marker retains the original setup label. Processor enumeration comes from the paired firmware tables. `-SerialKd` selects the KD1 settings for G76J, including serial port 1 at 115200 baud and disabled crash auto-restart. Omitting it produces the initial setup BCD profile.

The final receipt is `base.json`. The directory also contains the detached `windows.vhdx`, both 4096-byte NTFS boot records, `esp-export/EFI`, `bcd.json` and the BCDEdit listing. Keep the original VHDX detached. The optional independent check needs Python and `python-registry` for the native BCD.

~~~powershell
python -B device/windows/check.py --base $Base --full
~~~

## 2. Build the paired firmware, SYSTEM and drivers

Use the [media builder](../media.py) with the base directory, the matching boot image template, and the media's `boot/boot.sdi` and `sources/boot.wim`. Move the private EFI tree, receipts and NTFS sectors intact if the media toolchain runs on another host. The detached Windows VHDX can stay on the Windows host.

The [storage generator](../drivers/storage/prepare.py) takes the resulting **raw SYSTEM.img** and the two NTFS sectors. Return its new source directory to the Windows WDK environment. Set `$SystemImage` to the raw SYSTEM file and use a Visual Studio developer shell for the [driver build](../drivers/build.py).

~~~powershell
$Storage = Join-Path $Work 'storage-source'
$Packages = Join-Path $Work 'packages'
python -B device/drivers/storage/prepare.py --system $SystemImage --ntfs-primary "$Base\ntfs-primary.bin" --ntfs-backup "$Base\ntfs-backup.bin" --out $Storage
python -B device/drivers/build.py --storage-source $Storage --out $Packages
~~~

Check each command's exit status before continuing. A storage-only build omits touch, which may make setup unusable. Wi-Fi requires additional private inputs. The installation WIM and the auxiliary boot WIM serve different purposes. The steps below service the installed Windows volume. Any independent maintenance PE that needs UFS access requires its own matching boot storage driver.

## 3. Install into a new offline copy

~~~powershell
$WindowsOut = Join-Path $Work 'windows-out'
.\device\windows\Install-Offline.ps1 -Base $Base -Packages $Packages -Out $WindowsOut -G76JTranslation
~~~

[Install-Offline.ps1](Install-Offline.ps1) compares the package inventory and catalog signatures with the generated public certificate. It copies the VHDX and registers that certificate in the copy's offline ROOT and TrustedPublisher stores. It stages HIDDEN1 first, followed by the available battery, button, GPIO, touch, Wi-Fi and Mali packages. Touch requires its GPIO provider. Windows selects each device against the firmware ACPI identity at boot.

The script verifies each published OEM INF, DriverStore files and the active ACPI binding in the SYSTEM or DRIVERS hive chosen by DISM. It verifies N976nUfs in both selected control sets as a boot-start kernel service in the SCSI Miniport group. A read-only remount checks NTFS, copies only the 64 GiB partition to `USERDATA.img` and compares a second whole-file hash. `servicing.json` is written last.

**Full export with less disk space.** Use `-SparseFile` with a new local NTFS directory. Run the following instead of the regular export if the VM has room for the VHDX copy and at least 34 GiB extra.

~~~powershell
$WindowsOut = Join-Path $Work 'windows-sparse'
.\device\windows\Install-Offline.ps1 -Base $Base -Packages $Packages -Out $WindowsOut -G76JTranslation -SparseFile
~~~

This produces a **64 GiB raw image**. Only the newly created output file receives the NTFS sparse attribute. Unwritten 64 KiB blocks read back as zero and every block containing nonzero data is written in full. The source hash and the independent file hash both cover all 64 GiB. Expect the same verification time as for a regular file. The receipt records `sparse_file`. This is a filesystem storage optimization, separate from the Android sparse image format. Copying the file elsewhere may require all 64 GiB.

The exporter refuses to write over 32 GiB of nonzero blocks and checks the NTFS allocation after flushing. If that limit is exceeded or sparse files are unsupported, leave the incomplete output aside and run the regular export in a fresh directory with sufficient space. `-SparseFile` and `-ServiceOnly` are mutually exclusive.

**Space-limited preflight.** Add `-ServiceOnly` to the same command with a new output path to exercise the offline installation, read-only CHKDSK and both NTFS boot-sector comparisons. This mode requires space for a copy of the base VHDX and at least 2 GiB of headroom. It preserves the serviced copy and writes `preflight.json`. It omits `USERDATA.img` and `servicing.json`, so the set verifier cannot accept this directory. For a complete image, run the standard command from the detached base in a fresh directory.

The optional G76J switch verifies four translator binaries, sets the x86 and x64 `LdarStlr` DWORDs in the copy before its first boot and checks persistence. It requires the KD1 BCD. The historical XTA3 procedure also addressed existing translations on a used installation. This fresh-image variant leaves all caches untouched. Its effect on the first boot has not been measured.

Run the [set verifier](../verify.py) with the media output directory, signed driver directory and serviced Windows output. All three directories must come from the same build.

~~~powershell
python -B device/verify.py --media $MediaOut --packages $Packages --windows $WindowsOut
~~~

## Verify the tooling without an image

Run these tests from a PowerShell session at the repository root. The Python fixture checks a synthetic NTFS pair and 18 one-sided changes. The PowerShell fixture parses the entry points and runs only their output selection and capacity helpers with in-memory substitutes. It checks all three modes, incompatible switches, altered boot records, unexpected full-export artifacts and invalid digest output. Neither test mounts storage.

~~~powershell
python -B device/windows/check.py
.\device\windows\Test-ServiceBoundary.ps1
~~~

## Evidence and failure handling

The original 23H2 installation reached setup on the phone. It used an earlier six-core profile and earlier peripheral revisions. The later seven-core configuration, touch update, Wi-Fi tests and Mali diagnostics occurred on separate boots. See the [23H2 records](../../experimental/sec90-windows-23h2/observations.md) and [platform report](../../docs/PLATFORM.md).

The public rebuild retains the fresh NTFS serial and regenerates storage bindings for it. The historical experiment matched a previously compiled storage driver. The final package set and pre-boot translation change are a new combination. An ARM64 Windows VM exercised the private image build and offline installation. See [the validation record](../VALIDATION.md) for tested versions, export verification and earlier receipt issues. The rebuilt files have not booted on a phone in these tests.

The commands never select a phone, change a physical disk layout, install a driver on the running OS or edit the host boot store. Temporary drive letters and uniquely named offline registry mounts exist during servicing. On failure, preserve the stopped output and logs. Check that any scratch image and temporary registry hive have detached. An absent final receipt means the output is incomplete. Start the failed pass in a new directory and keep the earlier matched set for recovery.
