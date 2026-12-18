# Build a matched installation for the SM-N976N

**[한국어 실기 재현 가이드](README.ko.md)** · [Validation record](VALIDATION.md) · [Deployment and recovery](DEPLOYMENT.md) · [Historical device evidence](../docs/PLATFORM.md)

Starting on [stock Android](stock/)? Prepare backups and recovery before unlocking. Finish the PC build through `matched.json` first. Use `check_layout.py` on the phone's GPT captures after [the ESP transition](stock/OPERATIONS.md#plan) and before transferring the files.

The Windows volume defines the identity that both UEFI and the boot disk driver must recognize. Create it first. Keep every output from a run together.

| Stage | Run on | Result |
| --- | --- | --- |
| [Apply Windows and create the BCD](windows/) | Windows ARM64 | A new private 4Kn VHDX, two NTFS sectors, EFI tree and receipts |
| [Build the firmware and SYSTEM](media.py) | Ubuntu 22.04 x86-64 | `BOOT.tar` (55 MiB boot.img), `SYSTEM.img` and `SYSTEM.tar` (1 GiB system.img) |
| [Generate storage bindings](drivers/storage/) and [build drivers](drivers/) | Windows ARM64 | Signed HIDDEN1 and peripheral packages, developer certificate |
| [Install drivers offline](windows/Install-Offline.ps1) | Windows ARM64 | `USERDATA.img` (64 GiB raw NTFS) and installation receipt |
| [Verify the complete set](verify.py) | Either | Hashes and 521 partition-relative ranges |

> [!WARNING]
> This development procedure replaces the existing OS and user data if deployed. Keep a complete private backup and an independent recovery path. The tools here operate on files and newly created virtual disks. They do not flash a phone. The media-free research ELF cannot boot Windows. [Review the device requirements](DEPLOYMENT.md) before considering a transfer.

## Prerequisites

Use the same Git commit in both environments. On Windows, clone under a short path such as `C:\src` and run `python -B device/drivers/build.py --check` before starting. Run from the repository root. Start with a fresh directory for each output. Keep files private, including the receipts, which can identify a volume.

- Supply your own Windows 11 **23H2 ARM64 22631.7714 Korean Pro**, `sources/install.wim` index 3, `boot/boot.sdi` and `sources/boot.wim`. Check [profile.json](profile.json). The loader, fonts and WIM must match the firmware profile. No Windows download or license is included.
- Supply your own LineageOS d2x `boot.img`. The historical template came from the 2026-10-04 build. Its recorded mirror no longer served the file when checked. The normal path requires the exact SHA-256 in the profile. For a **hardware-unverified** alternate [d2x build](https://download.lineageos.org/devices/d2x/builds), supply the independently verified digest with `--other-d2x-sha256 HEX`. The packer still checks the device fingerprint, Android 16, 55 MiB v1 layout, header addresses, command line, gzip ramdisk bounds and unsigned AVB hash structure. It cannot authenticate a vendor or establish bootloader acceptance.
- Use a dedicated Windows 11 ARM64 development VM. Install Python 3.10+, Visual Studio with ARM64 C++ tools, WDK integration, SDK and WDK 10.0.28000.0. Use elevated native Windows PowerShell 5.1 with MSBuild.exe on PATH. Allow 150 GiB free on a local NTFS volume for the regular path. See [storage options](windows/) for smaller workspaces. Check `Get-ExecutionPolicy -List` and `powershell.exe -NoProfile -Command Get-ExecutionPolicy`. Both the current shell and the signing subprocess need permission to run reviewed, locally checked-out, unsigned scripts.
- Use an Ubuntu 22.04 x86-64 build host with room for at least 12 GiB of work and executable temporary storage. Follow [the toolchain and four submodule steps](../docs/REPRODUCE.md) first. The private build additionally needs dosfstools, mtools and the hive reader shown below.

### Identify the Windows media

The original ISO was named `22631.7714.261112-1712.23H2_NI_RELEASE_SVC_IM_CLIENTMULTI_A64FRE_KO-KR.ISO` and measured 8,617,381,888 bytes. The name is a reference only. Two WIMs for the same build can have different hashes. To check before creating a disk, set the drive letter of your own mounted ISO below. Stop on a mismatch and keep the reference digests unchanged.

~~~powershell
$ISO = 'E:\'
$ProfileData = Get-Content -Raw -LiteralPath .\device\profile.json | ConvertFrom-Json
$Expected = [ordered]@{
    'boot\boot.sdi' = $ProfileData.files.'boot/boot.sdi'.sha256
    'sources\boot.wim' = $ProfileData.files.'sources/boot.wim'.sha256
    'sources\install.wim' = $ProfileData.install_wim
}
foreach ($File in $Expected.Keys) {
    $Actual = Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $ISO $File) -ErrorAction Stop
    if ($Actual.Hash -ne $Expected[$File]) { throw "Windows input mismatch: $File" }
    Write-Host "OK $File"
}
~~~

## 1. Create the base in Windows

The main example targets the later G76J seven-processor configuration with a KD1 serial debugger. It requires the UART setup described in [the deployment notes](DEPLOYMENT.md). The original first setup used six processors. To reconstruct that configuration, **omit** `-SerialKd`, set `--profile control` in step 2, append `--omit battery --omit mali` to the driver build and omit `-G76JTranslation`. Keep the two builds separate. Both are new combinations of existing work.

~~~powershell
$Work = 'D:\N976N'
$Base = Join-Path $Work 'base'
$Media = Join-Path $Work 'media'
$Storage = Join-Path $Work 'storage-source'
$Packages = Join-Path $Work 'packages'
$Output = Join-Path $Work 'windows'
Get-Command MSBuild.exe
.\device\windows\New-Base.ps1 -InstallWim "$ISO\sources\install.wim" -Out $Base -SerialKd
~~~

Create the parent `D:\N976N` beforehand. Leave `windows.vhdx` detached on Windows. Copy `base.json`, `bcd.json`, `ntfs-primary.bin`, `ntfs-backup.bin` and the entire `esp-export` tree to `$HOME/n976n-private/base/` in Ubuntu. Retain the EFI file names and case. Put the setup SDI and WIM under `iso/` using the original relative names.

## 2. Generate SYSTEM and BOOT in Ubuntu

~~~sh
sudo apt-get install -y python3-venv dosfstools mtools
python3 -m venv .venv
. .venv/bin/activate
python3 -m pip install python-registry==1.3.1 enum-compat==0.0.3 unicodecsv==0.14.1
P="$HOME/n976n-private"
python3 -B device/windows/check.py --base "$P/base"
python3 -B device/media.py --profile g76j --jobs 4 --base "$P/base" \
  --template "$P/boot.img" --boot-sdi "$P/iso/boot/boot.sdi" \
  --boot-wim "$P/iso/sources/boot.wim" --out "$P/media"
~~~

One alternate available at the time of testing was the [2026-12-13 d2x boot image](https://mirrorbits.lineageos.org/full/d2x/20261213/boot.img). Its [published metadata](https://download.lineageos.org/api/v2/devices/d2x/builds) gave SHA-256 `ed4dd8199cfc0a78382fcee5e195d44fb0892f1993ad49f1a9a68cf7da7fa884`. For that file only, add `--other-d2x-sha256 ed4dd8199cfc0a78382fcee5e195d44fb0892f1993ad49f1a9a68cf7da7fa884` to the command. Build retention is limited. Only compare against the digest for the exact file and date.

Wait for `media.json`. Pair BOOT and SYSTEM from the same run. FAT directory timestamps can change the SYSTEM digest in `media.json` even if you reuse the same source files. The local verifier checks it again before producing a readback plan. The builder compares the FAT32 payloads with their sources, derives the FAT12 and volume headers, compiles the DSDT and firmware, checks the linked payloads and reopens both archives. Copy the **entire** resulting `media` directory back to `$Media` in Windows.

## 3. Build and install the drivers in Windows

~~~powershell
$Pair = @('--system', "$Media\SYSTEM.img", '--ntfs-primary', "$Base\ntfs-primary.bin", '--ntfs-backup', "$Base\ntfs-backup.bin")
python -B device/drivers/storage/prepare.py @Pair --out $Storage
if ($LASTEXITCODE) { throw 'Storage generation failed' }
python -B device/drivers/storage/prepare.py @Pair --verify $Storage
if ($LASTEXITCODE) { throw 'Storage binding failed' }
python -B device/drivers/build.py --storage-source $Storage --out $Packages
if ($LASTEXITCODE) { throw 'Driver build failed' }
.\device\windows\Install-Offline.ps1 -Base $Base -Packages $Packages -Out $Output -G76JTranslation -SparseFile
python -B device/verify.py --media $Media --packages $Packages --windows $Output --out "$Work\matched.json"
if ($LASTEXITCODE) { throw 'Stop. The set could not be verified.' }
~~~

The default packages include UFS, GPIO, touch, side buttons, battery control and Mali MMU6 diagnostics. Optionally append `--wifi-stock D:\N976N\wifi` to the build after supplying [all three HXJ2 vendor files](drivers/wifi_inputs.py). For input and storage alone use `--omit battery --omit mali`. [Review driver versions and risks](drivers/). MMU6 does not implement hardware graphics acceleration.

`-G76JTranslation` seeds the x86 and x64 translator policy on a fresh image. Historically it was applied later. `-SparseFile` saves space on the **host NTFS volume**. The logical output is still a 64 GiB raw partition, including zero-filled ranges. Omit this option to allocate the entire file. `-ServiceOnly` stops before exporting USERDATA and cannot produce a deployable set.

A successful `matched.json` identifies local files only. Reformatting Windows, changing the boot sector, swapping a BCD or mixing other packages invalidates the pairing. See [deployment and recovery](DEPLOYMENT.md) for the device checkpoints and [validation](VALIDATION.md) for the limits of the evidence.
