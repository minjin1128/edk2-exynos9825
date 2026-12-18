# 갤럭시 노트10+ 5G에서 Windows 구동하기

[English](README.md) · **한국어**　 | 　[재현 가이드](docs/REPRODUCE.md) · [1차 개발 기록](docs/PHASE-1.md) · [실기 결과](docs/PLATFORM.md)

![Exynos 9825의 A55 세 개, A75 두 개, M4 두 개를 사용한 23H2 구성입니다. 휴대전화 화면은 설명용 그림입니다.](docs/assets/phase-one.svg)

**1차 개발을 종료했습니다.** 삼성 **SM-N976N**에서 EDK II 기반 UEFI로 Windows 11 23H2 ARM64 바탕화면에 진입했습니다. Windows가 논리 프로세서 **7개**와 성능 등급 3개를 인식했습니다. 여러 부팅에서 UFS 읽기·쓰기, 터치 입력과 Wi-Fi 송수신도 확인했습니다.

**순정 단말에서 시작하신다면 [순정 준비부터 Android 원복까지](device/stock/README.ko.md)를 먼저 읽어 주세요.** 잠금 해제 전 백업, TWRP 진입, SYSTEM의 GPT 유형 전환, Windows 설치와 복구를 순서대로 설명합니다. [현장 대조표](device/stock/OPERATIONS.md)에는 내 백업으로 PC에서 먼저 연습하는 방법과 중단 지점별 원복 순서가 있습니다. 전체 왕복 과정은 실기 미검증입니다.

**직접 설치용 파일을 만드실 분은 [SM-N976N 실기 재현 가이드](device/README.ko.md)부터 읽어 주세요.** 각자 준비한 Windows와 d2x 부팅 원본으로 BOOT TAR, SYSTEM, USERDATA를 만들고 같은 디스크에 맞춘 ARM64 드라이버를 오프라인으로 설치합니다. [검증 범위](device/VALIDATION.md)와 복구 조건을 먼저 확인하세요.

아래 빠른 검사는 Windows 원본이 필요 없습니다. 이 경로의 연구용 ELF에는 부팅 파일이 빠져 있어 단말에 쓸 수 없습니다.

## 처음 받으셨다면

Python 3.10 이상만 있으면 다음 명령으로 공개 파일의 해시, 입력 거부 동작, CPU 관측 자료와 드라이버 자원 설정을 확인할 수 있습니다.

```sh
git clone https://github.com/minjin1128/edk2-exynos9825.git
cd edk2-exynos9825
python3 -B reproduce.py --quick
```

Clang과 Clang++을 설치한 64비트 Linux나 macOS에서는 아래 명령으로 ACPI 표를 직접 생성하고 저장장치·Wi-Fi·GPU 모형까지 시험할 수 있습니다.

```sh
git submodule update --init external/edk2
python3 -B reproduce.py
```

**ARM64 펌웨어를 빌드하려면** [Ubuntu 재현 절차](docs/REPRODUCE.md)를 따라 주세요. EDK II 하위 모듈 세 개를 추가한 뒤 `python3 -B reproduce.py --sanitize --firmware`를 실행하면 됩니다. [G76J 소스](firmware/g76j/)와 [GitHub Actions 결과](https://github.com/minjin1128/edk2-exynos9825/actions/workflows/reproduce.yml)도 함께 확인할 수 있습니다.

## 어디까지 확인했나요?

| 분야 | 실기에서 확인한 내용 | 남은 한계 |
| --- | --- | --- |
| [부팅·화면](docs/PHASE-1.md) | 10월 20일 WinPE 바탕화면 진입 후 설치형 Windows 구동 | 부트로더에서 물려받은 프레임버퍼를 사용했습니다. |
| [CPU·ACPI](experimental/sec90-windows-23h2/) | A55 3개, M4 2개, A75 2개를 `0 2 3 6 7 4 5` 순서로 공개했습니다. | 물리 CPU1은 제외했습니다. 8코어와 다른 Windows 빌드까지 검증한 결과로 확대할 수 없습니다. |
| [저장장치](experimental/sec90-storage/) | 이 프로젝트의 Windows용 UFS 드라이버로 읽기·쓰기를 확인했습니다. HIDDEN1은 Windows에 보이는 파티션을 제한합니다. | 공개 시험은 합성 GPT와 메모리 모형을 사용합니다. |
| [터치·버튼·전원](docs/PLATFORM.md) | 터치 HID 보고, 볼륨 키, 배터리 정보와 A55 클럭 전환을 확인했습니다. | 종료·충전·장시간 사용의 안정성은 미확인입니다. |
| [BCM4375 Wi-Fi](experimental/sec90-peripherals/) | .4.25에서 포트 승인과 양방향 트래픽을 확인했습니다. 별도로 웹 접속 보고도 있었습니다. | 연결 지속성과 .4.26의 실기 성능은 미확인입니다. |
| [Mali-G76](experimental/sec90-mali-g76/) | 전원·카운터·시험 인터럽트를 확인했고 UEFI에서 NOP 쓰기 후 복귀했습니다. | WV1 `WRITE_VALUE`는 로컬 빌드·모형 시험까지 완료했습니다. 실기 작업과 WDDM 가속은 검증하지 못했습니다. |

## 어떤 소스를 보면 되나요?

- **최신 Windows 연구 기준**은 [G76J](firmware/g76j/)입니다. [23H2 전환 기록](experimental/sec90-windows-23h2/observations.md)에는 같은 코어 조합에서 순서를 바꿨을 때 달라진 결과가 있습니다.
- **저장장치와 주변장치 변화**는 [11월 SEC89](experimental/sec89-2026-11-16/), [12월 10일 플랫폼](experimental/sec90-platform-2026-12-10/), [최종 실기 기록](docs/PLATFORM.md) 순서로 볼 수 있습니다.
- **첫 WinPE 성공 기준**인 SEC68은 루트의 [플랫폼](N976nPlatformPkg/)·[진입부](entry/)·[빌드 도구](tools/)에 보존했습니다. 이 경로는 [별도 빌드 절차](docs/BUILDING.md)와 정확히 일치하는 외부 입력이 필요합니다.

G76J와 NVOB는 GPU를 Windows에 전달하는 방식이 다릅니다. 각 펌웨어와 드라이버의 대응 관계는 [GPU 실험 기록](experimental/sec90-mali-g76/EVIDENCE.md)에서 확인할 수 있습니다.

## 출처와 배포 범위

[TianoCore EDK II](https://github.com/tianocore/edk2), [NTDEV Exynos 9810](https://github.com/ntdevlabs/exynos9810-woa), Mu-Silicium과 삼성 공개 소스 등에서 출발했습니다. [출처](docs/ORIGINS.md)와 [NOTICE](NOTICE)를 참고해 주세요. 루트의 자체 도구와 문서에는 [MIT 라이선스](LICENSE)를 적용하며 구성요소별 GPL·BSD·Mbed TLS 등의 조건은 유지합니다. 상용 바이너리, 서명 자료, 개인 기록과 복구 이미지는 배포하지 않습니다.
