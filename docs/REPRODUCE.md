# Reproduce Phase 1

[순정 단말 준비와 원복](../device/stock/README.ko.md) · [Starting on stock Android](../device/stock/) · [GPT and transfer reference](../device/stock/OPERATIONS.md)

For BOOT.tar, SYSTEM, USERDATA and offline driver installation, use the [device guide](../device/) · [한국어 실기 재현](../device/README.ko.md). This page covers the media-free path.

[English overview](../README.md) · [한국어 안내](../README.ko.md) · [Firmware internals](../firmware/g76j/) · [Test workflow](../.github/workflows/reproduce.yml)

**Target**　SM-N976N · Windows 11 23H2 ARM64 research configuration · G76J

아래 절차는 휴대전화와 Windows 원본 없이 실행할 수 있습니다. 1단계는 공개 파일과 기록을 확인합니다. 2단계는 호스트에서 C와 어셈블리를 다시 빌드해 시험합니다. 3단계는 Windows 미디어를 제외한 G76J ARM64 펌웨어를 빌드합니다. 실제 단말 부팅과 Windows 설치는 이 절차의 검증 범위에서 제외됩니다.

Run from the checkout root. The checks use temporary files and local compilers. Fetching dependencies requires a network connection. After setup, the tests and firmware build work offline. Use a fresh checkout to avoid mixing different snapshots.

## 1. Verify the source set

Git and Python 3.10 or later are sufficient. No pip packages are required.

```sh
git clone https://github.com/minjin1128/edk2-exynos9825.git
cd edk2-exynos9825
git rev-parse HEAD
python3 -B reproduce.py --quick
```

Save the commit printed by Git with your results. Run `git checkout --detach <commit>` in a fresh clone to revisit it. The [input manifest](../config/phase1.json) covers the new code and fixtures plus their selected root dependencies. SHA-256 detects a changed file relative to this checkout. It does not authenticate the publisher. The quick run also checks 8 SEC68 input contracts, 7 processor evidence tests, both GPU project definitions and the ASL resource layout.

## 2. Run the host models

Use a 64-bit little-endian Linux or macOS host with Clang, Clang++, the AArch64 integrated assembler and an executable temporary directory. On Ubuntu 22.04, install the following once. The list also covers step 3.

```sh
sudo apt-get update
sudo apt-get install -y git ca-certificates python3 python3-distutils build-essential \
  uuid-dev clang llvm lld libclang-common-14-dev acpica-tools
```

Initialize only the EDK II header tree for this step. On macOS, use the command line developer tools and a current Python 3.

```sh
git submodule update --init external/edk2
python3 -B reproduce.py
python3 -B reproduce.py --sanitize
```

The second invocation adds AddressSanitizer and UndefinedBehaviorSanitizer coverage to selected models. The storage and GPU scripts select the instrumented build, and the Wi-Fi script runs both variants. Each run ends with `PASS   Public research checks only. No hardware was used.`

| Check | What to compare | To investigate a difference |
| --- | --- | --- |
| CPU and interrupts | 848-byte AP entry, 642-byte MADT, 196-byte PPTT, 7 matching HAL entries and 42 matching class fields | [Generate the tables separately](../experimental/sec90-windows-23h2/) |
| Storage | 32 hidden entries in the synthetic control and 31 with a changed name. Both GPT copies and 704 copy cases checked | [HIDDEN1 bounds and fixtures](../experimental/sec90-storage/) |
| Wi-Fi | 256 receive-mask combinations, 95 table calls, recorded timing calculations | [Filter and table replay](../experimental/sec90-peripherals/) |
| Mali-G76 | MMU6 model 30,473 scenarios. WV1 model 2,262 runs and 22,528 word mutations | [Host models and optional ARM64 WDK build](../experimental/sec90-mali-g76/) |

## 3. Compile the G76J research firmware

Use Ubuntu 22.04 x86-64 and its default Clang/LLVM 14. Use an executable temporary filesystem with room for the EDK II sources, BaseTools and the build tree. No phone, Android boot template, proprietary fonts, BCD or SYSTEM image is required.

```sh
git -C external/edk2 submodule update --init \
  BaseTools/Source/C/BrotliCompress/brotli \
  MdePkg/Library/BaseFdtLib/libfdt \
  MdePkg/Library/MipiSysTLib/mipisyst
python3 -B reproduce.py --sanitize --firmware
```

This command runs the instrumented host checks, compiles the DSDT, builds the AArch64 platform, links the entry wrapper and validates the linked ELF. It prints the hashes and releases the temporary directory. To retain outputs instead, follow the [reference build](../firmware/g76j/#compare-builds) instructions. The diagnostic ELF omits Windows payloads and rejects the private volume binding. **Do not use it as a boot image.**

## Troubleshooting

| Symptom | Check |
| --- | --- |
| `Source missing or changed` | Check `git status --short` and your checkout revision. Keep source bytes and original line endings. Downloading just one subdirectory omits dependencies. |
| Missing `BaseFdtLib` or Brotli files | Run all three nested submodule initializations. A ZIP of the source tree does not include Git submodule history. The builder exports exact Git objects. |
| `Unexpected AML` | Check `iasl -v` for 20200925. The generated offsets are tied to the full AML hash. |
| Permission denied for an executable in a temporary folder | Choose a local executable filesystem for `TMPDIR`. The fixed-path reference run also needs an executable `/dev/shm`. |
| Header or compiler mismatch | Check `git -C external/edk2 rev-parse HEAD` and `clang --version`. Use a fresh clone for comparisons. |
| Successful build with different hashes | Debug paths are embedded. Compare [fixed-path runs](../firmware/g76j/#compare-builds) with the same package versions. Keep your own receipts. |

## Outside this recipe

- [SEC68](BUILDING.md) has a different media contract and an earlier one-CPU platform. Follow its dated instructions separately.
- Full Windows setup used licensed Microsoft media, original boot components, a specific disk layout and installed drivers. Those inputs and matched recovery packages are outside this repository.
- The optional WDK recipe builds unsigned diagnostic targets. This project supplies no signing credentials or online installation utility. A passing model says nothing about DMA completion on a physical GPU.
- To report a discrepancy, include the commit, tool versions, command, failing check and expected versus observed value. Remove device IDs, personal paths, network names and keys from logs.
