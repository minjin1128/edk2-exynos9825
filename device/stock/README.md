# From stock Android to Windows and back

**[한국어 순정 출발 안내](README.ko.md)** · [Commands and rollback table](OPERATIONS.md) · [Build the media](../README.md) · [Device checks](../DEPLOYMENT.md)

This guide applies only to the **Korean Galaxy Note10+ 5G SM-N976N** with the recorded Exynos 9825 and 4Kn LUN0 geometry. Use a spare device. Windows replaces Android on the internal drive.

> [!CAUTION]
> Unlocking erases user data. Back up your files, accounts and second factors **before unlocking**. Installing custom software may permanently trip the [Knox Warranty Bit](https://docs.samsungknox.com/admin/fundamentals/kbas/kba-360039680233/). Returning to stock firmware cannot reset it. A GPT error can prevent recovery. Stop at the offline exercises if you cannot independently recover this model.

| Starting point | What to do |
| --- | --- |
| Locked Android | Prepare backups, stock recovery firmware and a verified Windows set first |
| Unlocked, working TWRP | [Identify and capture](OPERATIONS.md#capture) before changing anything |
| Original Basic Data SYSTEM | [Rehearse the GPT change on files](OPERATIONS.md#plan) |
| Previously converted SYSTEM | [Check the existing ESP](OPERATIONS.md#existing). Confirm the original backup, exact ESP state and matching hardware. Skip the conversion |
| Interrupted installation | [Classify the two GPT copies](OPERATIONS.md#rollback) before attempting recovery |

## 1. Prepare while Android still works

Record the exact model, CSC, bootloader revision, storage configuration and build. Obtain a trusted, complete stock BL, AP, CP and CSC set for your product and revision, a recovery PC and reliable USB. [Samsung rollback protection](https://docs.samsungknox.com/admin/fundamentals/whitepaper/samsung-knox-mobile-security/system-security/hw-backed-security/) can prevent a downgrade. The observed build was `N976NKSU2HXJ2`. Do not downgrade to match the example.

Build with [your own Windows 11 ARM64 media](../README.md) through `matched.json`, before touching the phone. Only the actual phone deployment requires the ESP check. The LineageOS d2x boot template is a PC input. Installing LineageOS is unnecessary. For a reconstruction of the recorded first setup, choose `--profile control`, omit `-SerialKd` and `-G76JTranslation`, and use `--omit battery --omit mali`. The later G76J example assumes a serial debugger and a VBUS-free UART connection. Keep the builds separate.

## 2. Establish independent recovery

1. Follow the [d2x key combinations](https://github.com/LineageOS/lineage_wiki/blob/main/_data/devices/d2x.yml) and [Exynos prerequisites](https://github.com/LineageOS/lineage_wiki/blob/main/_includes/templates/device_specific/before_recovery_install_samsung_exynos9xxx.md). Connect to Wi-Fi, enable developer options using the build number and check OEM unlocking. Power down, hold both volume keys and connect USB to a PC. Follow the phone's unlock and erase prompts. After setup, reconnect to Wi-Fi and verify the unlock state again. Stop if the option is absent or policy prevents it.
2. Read [Team Win's d2x instructions and linked support thread](https://twrp.me/samsung/samsunggalaxynote10plus5G.html) for recovery and AVB/vbmeta requirements specific to your firmware. A recovery image alone can leave a stock device unbootable. The project has no validated universal vbmeta file or flag combination. Resolve compatibility before proceeding. The recorded [TWRP archive](https://dl.twrp.me/d2x/) was `twrp-3.7.0_9-1-d2x.img.tar`, SHA-256 `35b127dc2cd4ed9775612c25daf677cfed92e57c89ed896d76a1b066c4b83e74`.
3. For the supported Odin recovery method use the d2x recovery archive in AP/PDA after the prerequisites. Leave PIT and Re-Partition untouched. Immediately enter recovery with Volume Up and Power during restart while connected to the PC. Verify independent access to TWRP and Download Mode. Do not format Data or depend on booting Android for recovery.

## 3. Capture, plan and inspect

Follow [A and B](OPERATIONS.md#capture) in a dedicated Linux Bash session. Verify the selected serial, board, root TWRP, all aliases, sector size and storage capacity. Unmount Data, System and Cache normally where applicable. Check all LUN0 users, including processes outside the current mount namespace. The historical check stopped when Data was still mounted.

| Name | Node in recovery | First 4Kn LBA | 4Kn blocks | Full backup in bytes |
| --- | --- | ---: | ---: | ---: |
| BOOT | sda14 | 27264 | 14080 | 57,671,680 |
| SYSTEM | sda26 | 96768 | 1582080 | 6,480,199,680 |
| USERDATA | sda34 | 2236928 | 60237824 | 246,734,127,104 |

LUN0 is 255,902,875,648 bytes. Linux sysfs start and size use 512-byte units, so divide both by eight for this 4Kn table. Preserve two matching GPT captures, the full partition backups, device-specific recovery material including EFS and modem data, and the recovery and verified-boot state privately. Verify two independent copies. The three partitions alone require about 236 GiB. The HXJ2 CSC contained `D2X_KOR_SINGLE.pit` with SYSTEM identifier 26 at record index 35. A zero USERDATA count means the remaining space. Check actual device mapping separately. PIT does not contain the GPT type.

[Steps C and D](OPERATIONS.md#plan) use `plan.py` on ordinary local files. It validates the 24 KiB and 20 KiB pair and computes the reference sectors in both directions. Only the SYSTEM type changes from Microsoft Basic Data to ESP, with recalculated CRCs. Keep the unique GUID, name, bounds, 512-byte header size, PMBR and all other partitions. No resizing or formatting is involved. Update the [backup copy first](https://uefi.org/specs/UEFI/2.9_A/05_GUID_Partition_Table_Format.html).

Use [one verified operation](OPERATIONS.md#one) per row. The position of each bit in `BHPM` identifies a sector, with 0 for original and 1 for converted. Compare the complete edges before and after every operation. Do not boot, rescan, run Odin or allow generic GPT repair in a mixed state. Require `1111` from the newly acquired phone edges and exit 0 from `check_layout.py` before installation.

## 4. Install and verify

Use [E and F](OPERATIONS.md#images) and the [partition-relative transfer table](../DEPLOYMENT.md). Check all 512 USERDATA ranges, then eight SYSTEM ranges. Change BOOT last. Read each range before deciding whether to write. Stage only one checked range in RAM, log the uncertain state durably before writing, flush and verify once. Stop on any mismatch. Compare fresh, exact-length raw readbacks before Windows changes the volumes. Both GPT edges must still match the pre-transfer ESP state.

Compare the three full hashes and all 521 ranges with `matched.json`. For KD1, finish all USB operations before connecting the VBUS-free UART and debugger. Only then select **Reboot → System** manually. Record setup, desktop, input and actual driver selection separately. Touch failed after a warm restart into the historical six-core setup and worked after a cold boot. Its cause was not measured.

<a id="restore"></a>
## 5. Recover

- After an interruption, confirm the previous writer has stopped before reacquiring anything. Use [the exact rollback table](OPERATIONS.md#rollback). Stop on an unrecognized state. Never overwrite a damaged or unrelated GPT by guessing. For a Windows retry recheck all ranges from the beginning.
- **Return to stock Android.** Save any new Windows files first. In recovery, restore the original GPT from your own capture, one documented sector at a time. Require `0000` and byte equality of both edges. The ESP-only checker should now reject SYSTEM. Do not boot the mixed contents. Use the verified stock recovery procedure for your model in Download Mode. For an Odin clean install use one compatible release and match BL, original AP, CP and CSC to their slots. [Package example](https://samfrew.com/download/Galaxy__Note10%2B__5G__/qf8O/KTC/N976NKSU2HXJ2/N976NOKR2HXJ2). Plan for a clean reset. Do not rely on HOME_CSC to preserve data. Do not supply a PIT, select Re-Partition or use NAND Erase. Stop on failure and keep logs. After successful stock restoration follow any stock reset prompts. Verify Android setup, model, capacity, cellular service, Wi-Fi, touch and reboot before restoring personal files. Relocking is outside this procedure. Do not relock a modified device.
- **Return to a prior snapshot.** Only restore compatible full volumes with their original boot chain and encryption state. Restore USERDATA and SYSTEM first, verify both, restore BOOT last. A previous Windows set may require ESP, so do not apply Android rollback to that set. Restoring locked credentials or destroyed encryption keys from a post-unlock snapshot is not guaranteed.
- If independent recovery is unavailable or a write remains uncertain, preserve the evidence and seek [Samsung service](https://www.samsungsvc.co.kr/).

**Evidence boundary.** The GPT transition ran on a phone that already held Windows files. A later six-core deployment verified 521 ranges. A successful stock Android recovery was reported **before** that GPT transition. A complete stock → rebuilt Windows → stock run remains unverified. [Full validation record](../VALIDATION.md).
