# Build Windows ARM64 driver packages

[Windows base and installation](../windows/) · [Bind HIDDEN1 to your volumes](storage/) · [Device observations](../../docs/PLATFORM.md) · [Source notices](NOTICE.md)

Build a matching set for **SM-N976N, G76J firmware and Windows 11 23H2 ARM64**. Start with your own Windows media. A second private input, the Samsung vendor firmware, is needed only for Wi-Fi.

## Which packages to build

| Package | Driver version | G76J ACPI ID | Purpose and limits |
| --- | --- | --- | --- |
| [storage](storage/) | 0.89.2.18 | NNUF0078 | HIDDEN1 boot storage. Required. Bound to one FAT32 SYSTEM and NTFS pair. |
| [gpio](gpio/) | 0.90.1.2 | NNTC0091 | TRACE1 GPIO provider for the touch interrupt. |
| [touch](touch/) | 0.0.90.5 | NNTC0092 | WARM2 FIX1 HID input. Requires GPIO. The recorded successful run never exercised the two new recovery branches. |
| [buttons](buttons/) | 0.90.1.1 | NNBK0090 | BUTTONS1 side keys. Suspend and wake remain unverified. |
| [battery](../../experimental/sec89-2026-11-16/source/n976n-bringup/windows/sec89-charge-control3-fix1/) | 0.89.0.606 | NNBT0089 | CONTROL3 FIX1 includes charge control. Stale readings and a bus timeout were observed. Do not rely on it for charging. |
| [mali](../../experimental/sec90-mali-g76/source/mmu6/irq/) | 0.90.1.16 | N97G0004 | MMU6 diagnostics. The phone reported partial results. GPU acceleration remains unavailable. |
| [wifi](wifi/) | 0.90.4.26 | N97W0005 | Optional FIX25 WiFiCx station candidate. Device traffic results belong to earlier revisions. |

By default the build includes the first six rows. Use **`--omit battery --omit mali`** for storage and input only. `--storage-only` omits all peripherals, which can leave setup without input. A55 clock control and the WV1 GPU experiment are outside this profile.

## 1. Check the checkout

Run from the repository root with Python 3.9 or newer. Preserve the original bytes and line endings. No Python packages are required.

~~~sh
python -B device/drivers/build.py --check
~~~

This checks [source hashes](inputs.json), stages a temporary copy, compares INF bindings with the [G76J DSDT](../../firmware/g76j/N976nPlatformPkg/Library/PlatformBootManagerLib/AcpiBspDsdt.asl), and checks WDK projects and local includes. The GPIO project shares two ABI headers with touch. The build reconstructs the historical relative include paths. The battery project uses shared code from the same SEC89 snapshot.

The basic check skips the volume-specific storage project and reports two pending Wi-Fi files. Supply `--storage-source` and optionally `--wifi-stock` to check private inputs too. Check mode uses no WDK tools, certificates or devices.

## 2. Prepare private inputs

Create the [Windows base](../windows/) and [media](../media.py), then follow the [storage instructions](storage/) to generate and verify the private source tree. Recreate the tree and all packages if either volume changes. Keep `storage-inputs.json` with its files.

**Optional Wi-Fi.** For the matching SEMCO module, extract these files unchanged from the stock KOO HXJ2 vendor image into one private folder. They are under Android's `/vendor/firmware/`. Do not substitute a personal device partition or calibration dump.

| File | Bytes |
| --- | ---: |
| `bcmdhd_sta.bin_b1` | 1,297,036 |
| `nvram.txt_CS01_semco_b1` | 13,546 |
| `bcmdhd_clm.blob` | 28,736 |

[The converter](wifi_inputs.py) pins each SHA-256, packs NVRAM, generates `Payload.c` and `RadioClm.c` in scratch and checks both hashes against the original FIX25 inputs. Different modules or firmware revisions need separate validation. The resulting driver embeds these private inputs. Keep it and any serviced image private.

## 3. Build and sign

Use a private Windows development VM, Visual Studio with MSVC ARM64 tools (tested with MSBuild 18 on ARM64), SDK and WDK **10.0.28000.0** with the WDK Visual Studio integration, 64-bit Windows PowerShell 5.1 and .NET Framework 4.8. Wi-Fi requires the WiFiCx, NetAdapterCx and WDI components. Use a developer shell with `MSBuild.exe` on PATH. The default host is ARM64. Cross-building with `--host-arch x64` still targets ARM64 and requires the corresponding tools. The offline Windows steps have separate host requirements.

Choose a fresh output outside the checkout and a short, private temporary directory. Run in PowerShell.

~~~powershell
$Storage = 'D:\N976N\storage-source'
$Packages = 'D:\N976N\packages'
$options = @('--storage-source', $Storage)
# Optional changes before both commands
# $options += @('--wifi-stock', 'D:\N976N\vendor-files')
# $options += @('--omit', 'battery', '--omit', 'mali')
python -B device/drivers/build.py @options --check
if ($LASTEXITCODE) { throw 'Driver inputs failed verification' }
python -B device/drivers/build.py @options --out $Packages
if ($LASTEXITCODE) { throw 'Package build failed' }
~~~

[build.py](build.py) rebuilds `Release|ARM64` with WDK signing disabled, checks ARM64 PE headers and section permissions, then copies the original INFs and unsigned images into staging. [sign.ps1](sign.ps1) runs `InfVerif /w`, signs each SYS using SHA-256, generates the catalog with `Inf2Cat /os:10_VB_ARM64 /uselocaltime` and signs the catalog. Use a current clock. Leave historical `DriverVer` values intact.

The script checks a fresh RSA code-signing certificate's `NotBefore` against **2026-01-01 00:00:00 UTC**. It uses a temporary password-protected PFX for SignTool and removes it on exit. Use an isolated host because SignTool receives the temporary password in its process arguments. A forcibly interrupted build can leave private scratch behind. The builder does not register a trusted root, install a driver or contact a timestamp service. Each build uses a different certificate. The signatures are for development only.

## 4. Verify and hand over

[SignatureReadOnly.cs](SignatureReadOnly.cs) checks embedded and catalog CMS signatures, the signer's thumbprint, Authenticode image digest and both catalog members. The builder reopens the copied files and writes `packages.json` last. A partial output without that receipt is unusable. Look for one public `N976nDevelopment.cer`, the receipt, and one INF, SYS and CAT for each selected driver in separate folders.

Pass the entire directory as `-Packages` to the [offline installer](../windows/README.md). It works on a copy of the Windows base. Use [the final verifier](../verify.py) to tie the packages to the generated media and serviced image. A signed catalog and matching hashes cannot establish physical boot, input reliability, thermal safety or networking. The [recorded device results](../../docs/PLATFORM.md) span multiple builds and separate runs.
