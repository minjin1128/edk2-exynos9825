# SM-N976N 실기용 설치 파일 만들기

[English](README.md) · [검증 범위](VALIDATION.md) · [실기 관측 기록](../docs/PLATFORM.md) · [Windows 없이 시험하기](../docs/REPRODUCE.md)

순정 Android라면 [잠금 해제 전 준비와 복구 계획](stock/README.ko.md)을 먼저 확인하세요. 아래 2~6단계의 PC 작업은 순정 상태에서 끝낼 수 있습니다. 1단계의 `check_layout.py`는 [SYSTEM을 ESP로 전환한 뒤](stock/README.ko.md#gpt) 실기 전송 직전에 사용합니다.

**대상은 Exynos 9825를 탑재한 한국판 Galaxy Note10+ 5G SM-N976N입니다.** 본인의 Windows 원본에서 Windows를 꺼내 새 디스크를 만들고, 그 디스크를 인식하는 UEFI와 저장장치 드라이버를 함께 빌드합니다. 단말 연결 없이 마지막 검증까지 진행할 수 있습니다.

> [!CAUTION]
> 이식 연구용입니다. 실제 적용은 기존 Android와 사용자 데이터를 잃을 수 있습니다. 파일 생성과 PC 검증에는 단말이 필요 없습니다. 실제 적용에는 준비된 파티션 구성이 필요합니다. 저장소에 Windows·부팅 원본·Wi-Fi 펌웨어·인증서·완성 이미지가 들어 있지 않습니다.

| 만들어지는 파일 | 역할 | 크기 |
| --- | --- | ---: |
| `media/BOOT.tar` | `boot.img` 하나. d2x 헤더와 램디스크, ARM64 진입부, UEFI, ACPI, Windows 부팅 파일 | 내부 55 MiB |
| `media/SYSTEM.img` · `media/SYSTEM.tar` | 같은 FAT32 볼륨. TAR 안의 이름은 `system.img` | 내부 1 GiB |
| `windows/USERDATA.img` | Windows 본체와 드라이버가 설치된 4Kn NTFS 볼륨 | 64 GiB |
| `packages/` · `matched.json` | 개발 서명한 드라이버와 검증 결과, 전송 범위별 해시 | 설치마다 달라짐 |

**BOOT와 SYSTEM 두 개만으로는 Windows가 설치되지 않습니다.** `windows.vhdx`는 PC의 준비용 디스크입니다. 단말에 쓰는 USERDATA 이미지는 VHDX 안의 해당 파티션만 추출한 것입니다.

## 1. 원본과 복구 조건

- **Windows**는 직접 준비한 Windows 11 23H2 ARM64 **22631.7714 한국어 Pro, 인덱스 3**을 사용합니다. ISO에서 `sources/install.wim`, `sources/boot.wim`, `boot/boot.sdi`를 준비합니다. 버전 표기가 같아도 파일이 다르면 [원본 해시 표](profile.json)에서 거부합니다. 다른 언어, ESD, x64 및 다른 누적 업데이트는 별도 검증이 필요합니다.
- **BOOT 템플릿**은 보유한 LineageOS `d2x`의 원본 `boot.img`입니다. 실기 기준은 2026-10-04 배포본, SHA-256 `778df78d3d831fce33096c497b21287a74fb925336e8635d8aa5ee5408aa8424`입니다. 옛 미러의 파일은 내려갔습니다. 다른 원본을 쓰려면 아래의 별도 조건을 확인하세요.
- **Wi-Fi 선택 시** 본인 기기의 HXJ2 벤더 파일 3개가 추가로 필요합니다. [파일 이름과 해시](drivers/wifi_inputs.py)를 확인하세요. 기본 경로는 Wi-Fi를 생략합니다.
- **복구**는 본인 단말에서 복원 가능한 전체 백업, 기존 BOOT·SYSTEM과 대응하는 USERDATA 및 드라이버, 독립적으로 진입할 수 있는 복구 환경을 먼저 확보하세요. 모뎀·식별 정보·GPT·PIT 백업은 비공개로 보관합니다. 시도할 기기에서 사용자 제작 BOOT를 수용할 수 있어야 합니다. 잠금 해제, GPT 변환 및 실제 쓰기를 자동화하지 않습니다.

기존에 보관한 **같은 LUN0의 앞·뒤 1 MiB**를 다음처럼 대조합니다. 앞 24 KiB 및 뒤 20 KiB의 압축하지 않은 쌍도 가능합니다. 물리 드라이브 경로나 Windows에서 보이는 필터링된 디스크는 사용할 수 없습니다.

~~~sh
python3 -B device/check_layout.py --first /private/first.bin --last /private/last.bin
~~~

과거 실기에서 저장한 이식용 GPT는 이 검사를 통과했고, SYSTEM 유형이 Basic Data인 이전 기록은 거부됐습니다. 종료 코드 `0`만 다음 단계의 실기 레이아웃 조건을 만족합니다. `3`이면 HIDDEN1이 숨겨야 할 Android 영역 일부가 보일 수 있습니다. 다른 오류나 파일 부재 시 단말 적용을 중단하세요. 이 검사로 PIT 일치나 실제 대상 기기의 신원을 보장할 수는 없습니다.

| 4 KiB LUN0 | GPT 번호 | 시작 LBA | 물리 블록 수 | 사용할 앞부분 |
| --- | ---: | ---: | ---: | ---: |
| BOOT | 14 | `0x6A80` | `0x3700` | 55 MiB |
| SYSTEM | 26 | `0x17A00` | `0x182400` | 1 GiB |
| USERDATA | 34 | `0x222200` | `0x3972800` | 64 GiB |

SYSTEM은 ESP 유형, USERDATA는 Microsoft Basic Data 유형이어야 합니다. 같은 모델에서도 순정 SYSTEM 유형은 다를 수 있습니다. 불일치를 없애기 위해 검사 상수나 GPT를 임의로 바꾸지 마세요.

## 2. 두 빌드 환경 준비

두 PC 또는 VM에서 **같은 커밋**을 체크아웃합니다. Windows에서는 저장소 경로와 별개로 `D:\N976N`을 로컬 NTFS에 만듭니다. Linux에서는 비공개 작업 폴더를 `$HOME/n976n-private`로 가정합니다. 다른 경로를 써도 됩니다. 예제는 모두 저장소 루트에서 실행합니다.

~~~sh
git clone https://github.com/minjin1128/edk2-exynos9825.git
cd edk2-exynos9825
git rev-parse HEAD
python3 -B reproduce.py --quick
~~~

위 빠른 검사는 Ubuntu에서 실행합니다. Windows에서는 경로 길이 제한을 고려해 `C:\src`처럼 짧은 경로 아래에 복제하고 `python -B device/drivers/build.py --check`로 드라이버 소스를 먼저 확인하세요. Windows는 **ARM64 Windows 11 VM**, 관리자 권한의 네이티브 Windows PowerShell 5.1, Python 3.10 이상, Visual Studio ARM64 도구와 MSBuild, SDK·WDK `10.0.28000.0` 및 WDK 통합이 필요합니다. 아래 명령을 실행하는 **같은 셸**에서 `Get-Command MSBuild.exe`가 성공해야 합니다.

`Get-ExecutionPolicy -List`와 `powershell.exe -NoProfile -Command Get-ExecutionPolicy`로 현재 셸과 서명용 하위 프로세스의 정책을 확인하세요. `Restricted` 또는 `AllSigned`이면 저장소의 미서명 스크립트가 차단됩니다. 검토한 로컬 스크립트를 실행할 수 있는 전용 개발 VM을 사용하세요.

[Windows 공간 요구량](windows/)과 [드라이버 빌드 환경](drivers/)도 확인하세요. 가상 디스크 두 개와 내보내기 공간을 합쳐 150 GiB 이상 여유를 권장합니다. 서명된 Windows 배포용 드라이버로 인증된 구성은 아닙니다.

Ubuntu 22.04 x86-64에서 다음을 준비합니다. 임시 폴더는 실행 가능해야 하며 경로에 공백이 없어야 합니다. Linux 쪽은 최소 12 GiB 여유를 권장합니다.

~~~sh
sudo apt-get update
sudo apt-get install -y git ca-certificates python3 python3-venv python3-distutils \
  build-essential uuid-dev clang llvm lld libclang-common-14-dev acpica-tools \
  mtools dosfstools
python3 -m venv .venv
. .venv/bin/activate
python3 -m pip install python-registry==1.3.1 enum-compat==0.0.3 unicodecsv==0.14.1
git submodule update --init external/edk2
git -C external/edk2 submodule update --init \
  BaseTools/Source/C/BrotliCompress/brotli \
  MdePkg/Library/BaseFdtLib/libfdt \
  MdePkg/Library/MipiSysTLib/mipisyst
python3 -B reproduce.py --quick
python3 -B -m unittest discover -s device/tests
~~~

### 내 Windows 원본이 맞는지 확인하기

실기 기록에 남은 ISO 이름은 `22631.7714.261112-1712.23H2_NI_RELEASE_SVC_IM_CLIENTMULTI_A64FRE_KO-KR.ISO`이고 크기는 8,617,381,888바이트입니다. **파일 이름은 식별을 돕는 참고용입니다.** 저장소에는 이 파일이나 다운로드 링크가 없습니다. 같은 빌드 표시라도 파일이 다시 압축되면 해시가 달라질 수 있습니다.

Windows에서 원본을 연 드라이브를 `E:\` 대신 지정하세요. 다음 검사는 가상 디스크를 만들기 전에 필요한 세 파일의 SHA-256을 [저장소의 값](profile.json)과 대조합니다. 셋 중 하나라도 다르면 해당 원본은 이 절차의 검증 범위 밖입니다. 해시 표를 바꿔 진행하지 마세요.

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

## 3. Windows 원본에서 베이스 생성

실기의 최초 OOBE는 물리 CPU 0–5에서 진행했고 이후 7코어 G76J에 도달했습니다. **새 디스크에 G76J를 처음부터 적용한 결과는 실기 미검증**입니다. 예제의 주 경로는 최신 G76J와 KD1입니다. KD1은 부팅 전부터 VBUS 없는 UART 케이블과 시리얼 디버거 연결을 전제로 합니다. 해당 환경이 없다면 `-SerialKd`를 빼고 4단계에서 `--profile control`, 5단계에서 `--omit battery --omit mali`, 6단계에서 `-G76JTranslation` 생략으로 [6코어 재구성](control/)을 선택할 수 있습니다. 이 재구성도 새 후보입니다. 두 구성을 한 디렉터리에 섞지 마세요.

~~~powershell
$Work = 'D:\N976N'
$Base = Join-Path $Work 'base'
$Media = Join-Path $Work 'media'
$Storage = Join-Path $Work 'storage-source'
$Packages = Join-Path $Work 'packages'
$WindowsOut = Join-Path $Work 'windows'
.\device\windows\New-Base.ps1 -InstallWim "$ISO\sources\install.wim" -Out $Base -SerialKd
~~~

`New-Base.ps1`은 **새 파일 기반 VHDX만** 초기화·포맷합니다. DISM 적용 후 BCDBoot로 EFI를 만들고 기본 로더의 장치 두 개를 `locate=\N976N23H2.ID`로 연결합니다. `base.json`이 생겨야 이 단계가 끝납니다. 아래 항목을 Linux의 `$HOME/n976n-private/base/`로 복사합니다. 폴더 이름의 대소문자를 그대로 유지하세요.

~~~text
base.json        bcd.json          esp-export/EFI/  (하위 파일 전체)
ntfs-primary.bin ntfs-backup.bin
~~~

`windows.vhdx`는 6단계에 필요합니다. Windows PC에 그대로 두고 가상 디스크를 분리한 상태로 유지하세요. BCD·부팅 섹터·로컬 영수증은 다른 사람에게 제공하지 마세요.

## 4. Ubuntu에서 SYSTEM과 BOOT TAR 생성

`$P/iso`에 ISO의 `boot/boot.sdi` 및 `sources/boot.wim`을 원래 상대 경로대로 두고 `$P/boot.img`에 템플릿을 둡니다.

~~~sh
. .venv/bin/activate
P="$HOME/n976n-private"
python3 -B device/windows/check.py --base "$P/base"
python3 -B device/media.py --base "$P/base" --template "$P/boot.img" \
  --boot-sdi "$P/iso/boot/boot.sdi" --boot-wim "$P/iso/sources/boot.wim" \
  --profile g76j --jobs 4 --out "$P/media"
~~~

위 `media.py` 명령은 2026-10-04 원본 전용입니다. [LineageOS d2x 배포처](https://download.lineageos.org/devices/d2x/builds)에서 입수한 다른 템플릿은 **실험용**입니다. 배포자가 제공한 해시를 별도로 확인한 경우에만 `--other-d2x-sha256 <확인한 SHA-256>`을 붙이세요. 55 MiB, Android 16 d2x, v1/2048, 기존 주소·명령행, 램디스크 형식과 크기, 기존 AVB NONE 구조·해시를 검사합니다. 다른 모델이나 서명된 원본은 거부합니다. 형식 검사만으로 실기 수용 여부는 판정할 수 없습니다.

공개 당시 다시 구할 수 있었던 예시는 [2026-12-13 d2x BOOT](https://mirrorbits.lineageos.org/full/d2x/20261213/boot.img)입니다. [LineageOS 배포 목록](https://download.lineageos.org/api/v2/devices/d2x/builds)에서 `filename`이 `boot.img`인 항목의 `filepath`와 `sha256`을 대조하세요. 해당 일자 파일에만 아래 명령을 사용합니다. 배포처에서 이전 빌드를 내린 경우 다른 날짜 파일에 이 해시를 재사용할 수 없습니다.

~~~sh
HASH=ed4dd8199cfc0a78382fcee5e195d44fb0892f1993ad49f1a9a68cf7da7fa884
echo "$HASH  $P/boot.img" | sha256sum -c - &&
python3 -B device/media.py --base "$P/base" --template "$P/boot.img" \
  --other-d2x-sha256 "$HASH" --profile g76j \
  --boot-sdi "$P/iso/boot/boot.sdi" --boot-wim "$P/iso/sources/boot.wim" \
  --jobs 4 --out "$P/media"
~~~

두 BOOT 예시 중 한 가지만 실행합니다. **같은 원본으로 다시 빌드해도** FAT 디렉터리의 시간 정보 등으로 SYSTEM 전체 해시가 바뀔 수 있습니다. PC의 `verify.py`가 해당 실행의 `media.json`을 기준으로 해시를 대조합니다. 매번 같은 실행에서 나온 BOOT와 SYSTEM을 함께 사용하세요. `media.json`, `BOOT.tar`, `SYSTEM.img`, `SYSTEM.tar`가 모두 있어야 합니다. 출력 폴더 전체를 Windows의 `$Media`로 복사합니다. 펌웨어에는 이 BCD, 원본 부팅 관리자·글꼴, NTFS 부팅 섹터에서 생성한 값이 들어갑니다. 다시 포맷했다면 3단계부터 새 세트를 만드세요.

## 5. Windows에서 저장장치 바인딩과 드라이버 빌드

~~~powershell
$Pair = @('--system', "$Media\SYSTEM.img", '--ntfs-primary', "$Base\ntfs-primary.bin", '--ntfs-backup', "$Base\ntfs-backup.bin")
python -B device/drivers/storage/prepare.py @Pair --out $Storage
if ($LASTEXITCODE) { throw 'UFS source generation failed' }
python -B device/drivers/storage/prepare.py @Pair --verify $Storage
if ($LASTEXITCODE) { throw 'UFS volume mismatch' }
python -B device/drivers/build.py --storage-source $Storage --out $Packages
if ($LASTEXITCODE) { throw 'Driver build failed' }
~~~

빌드와 설치에 쓰는 개발 인증서는 로컬에서 새로 생성됩니다. 이 설치의 Windows 로더는 테스트 서명을 사용합니다. 기본 여섯 패키지는 UFS HIDDEN1 `.18`, GPIO, 터치, 버튼, 배터리, Mali MMU6 `.16`입니다. Wi-Fi가 필요하면 마지막 Python 명령에 `--wifi-stock D:\N976N\wifi`를 추가합니다. 배터리 제어와 Mali 진단을 생략하려면 `--omit battery --omit mali`를 추가합니다. [버전·ACPI ID·기능 한계](drivers/)를 확인하세요. MMU6는 진단용이며 WDDM 가속은 제공하지 않습니다.

## 6. 드라이버 설치와 세 이미지 대조

~~~powershell
.\device\windows\Install-Offline.ps1 -Base $Base -Packages $Packages -Out $WindowsOut -G76JTranslation -SparseFile
python -B device/verify.py --media $Media --packages $Packages --windows $WindowsOut --out "$Work\matched.json"
if ($LASTEXITCODE) { throw 'Do not use an unmatched set' }
~~~

드라이버는 첫 부팅 **전에** 복사본에 설치됩니다. [DISM 오프라인 드라이버 설치](https://learn.microsoft.com/en-us/windows-hardware/manufacture/desktop/add-and-remove-drivers-to-an-offline-windows-image?view=windows-11) 후 DriverStore, ACPI 연결, UFS 부팅 서비스와 개발 인증서를 대조합니다. `-G76JTranslation`은 실기에서 나중에 적용했던 x86·x64 정책을 새 설치에 미리 지정합니다. `-SparseFile`은 PC의 NTFS 빈 공간만 아낍니다. 결과는 **64 GiB raw**이며 Android sparse 형식으로 해석하면 안 됩니다. 이 옵션 없이도 동일한 형식으로 내보냅니다. `-ServiceOnly`는 설치 대조까지만 하고 `preflight.json`을 기록합니다.

성공하면 `matched.json`에 USERDATA 512개, SYSTEM 8개, BOOT 1개로 **총 521개의 대조 범위**가 기록됩니다. 이 값은 PC가 계산한 기준입니다. 실제 쓰기 결과는 단말에서 새로 읽은 파일로 대조해야 합니다.

`servicing.json`의 `userdata_sha256`은 소문자 16진수 64자리 한 개여야 합니다. 초기 버전에서는 디스크 분리 정보가 함께 저장돼 검사가 실패할 수 있습니다. 이 경우 업데이트한 스크립트로 `$WindowsOut`을 새 경로로 지정해 6단계를 다시 실행하세요. 기존 기록에서 값을 꺼내 수동으로 수정하면 안 됩니다.

[실기 적용과 중단 시 복구](DEPLOYMENT.md)를 읽고 `matched.json`이 나온 한 세트만 취급하세요. 폴더의 일부 파일만 생긴 경우나 오류가 난 경우에는 새 경로에서 해당 단계를 다시 시작합니다. 이전 세트에 덮어쓰지 마세요.
