# Six-processor Windows setup profile

Select `--profile control` in [media.py](../media.py) for a Windows 11 23H2 setup build with CPU0–5. Keep the same private Windows base, BOOT, SYSTEM, USERDATA and HIDDEN1 package together. Select the regular G76J profile for the later seven-processor Mali research configuration. Build each set in a separate directory.

Pass `--omit mali` to [the driver builder](../drivers/build.py) for the peripheral bundle, or use `--storage-only` for an isolated storage check. Leave `-G76JTranslation` off when [servicing Windows](../windows/README.md). [The verifier](../verify.py) rejects either G76J addition for this profile.

| Property | Control | G76J |
| --- | --- | --- |
| Physical CPU order in Windows ACPI | 0, 1, 2, 3, 4, 5 | 0, 2, 3, 6, 7, 4, 5 |
| Cores | Four A55 and two A75 | Three A55, two M4 and two A75 |
| UFS boot service | [HIDDEN1 .18](../drivers/storage/README.md) | Same per-volume binding rules |
| Mali diagnostic device | Absent | `N97G0004` |
| Reset journal role | Control | M4 |

CPU1 and CPU6 share affinity bits. The control path starts only selectors 1 through 5 after the boot processor. It validates the physical identity, affinity and GIC interface of each secondary before publishing its ACPI entry. The six-processor MADT, PPTT, DSDT, boot progress display and parking buffers use the same order.

## Rebuild and checks

Use the [G76J toolchain](../../firmware/g76j/README.md) from the repository root. Both commands work in a temporary directory without Windows media or device access.

```sh
python3 -B device/control/check.py
python3 -B device/control/check.py --link
```

The first command rejects a second overlay application, compiles the DSDT with iASL 20200925 and checks its full digest and 20 patch sites. The second also links the firmware with CLANGPDB and reports the DSDT copy count. Its zero-serial fixture prevents a Windows boot. Expect the final table retention check only when building with real media.

The full media builder selects UART debugging from the Windows base receipt. A local control build with private media passed the single-copy DSDT check in the DXE volume and produced a BOOT TAR. The check remains mandatory for each new media build.

## Evidence and limits

The original UNBLOCK1 Windows 23H2 setup reached Windows on the phone with CPU0–5 and the HIDDEN1 storage driver. An early warm boot had a touch failure. A cold boot restored touch. Keep an independent recovery path.

This build adapts the later public G76J source. The six-processor ASL matches the setup source after removing its optional AC16 clock and mailbox telemetry device. The new 52,394-byte AML has separate fixed offsets. The UFS resources and handoff fields match the original setup contract. Generate a fresh storage driver for the actual volume identities. Skip Mali diagnostics in this profile.

The reconstruction retains later AP checks, CPU efficiency classes and the reset journal. Hardware behavior with regenerated media, a new signing identity and this combination of changes remains unverified. The [platform report](../../docs/PLATFORM.md) distinguishes original observations from outstanding work.
