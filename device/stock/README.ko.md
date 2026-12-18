# 순정 SM-N976N에서 Windows 설치와 Android 복귀까지

[English](README.md) · [PC에서 설치 파일 만들기](../README.ko.md) · [현장 명령과 대조표](OPERATIONS.md) · [설치 후 점검](../DEPLOYMENT.md) · [검증 기록](../VALIDATION.md)

한국판 **Galaxy Note10+ 5G SM-N976N, Exynos 9825**, 아래 4Kn 저장장치 배치가 일치하는 예비 단말 전용입니다. 이식 과정에서 Android의 SYSTEM과 USERDATA를 Windows가 사용합니다. 듀얼 부팅이나 사용자 데이터 보존 설치를 지원하지 않습니다.

> [!CAUTION]
> 부트로더 잠금 해제에서 이미 초기화가 일어납니다. **개인 자료는 잠금 해제 전에 단말 밖으로 백업**하세요. 비공식 소프트웨어 사용으로 [Samsung Knox Warranty Bit](https://docs.samsungknox.com/admin/fundamentals/kbas/kba-360039680233/)가 바뀌면 순정 펌웨어를 다시 설치해도 돌아오지 않습니다. 독립 복구 환경과 검증한 순정 펌웨어를 마련할 수 없으면 PC 실습까지만 하세요.

| 출발 상태 | 시작할 곳 | 다음 단계로 넘어가는 조건 |
| --- | --- | --- |
| 잠긴 순정 Android | [준비](#prepare) | 계정·자료 복구 확인, 순정 패키지 확보, Windows 세트 완성 |
| 부트로더 잠금 해제와 TWRP 설치 완료 | [백업](#backup) | 내 단말의 원본 GPT 양쪽과 파티션 전체 백업 확인 |
| 원래 SYSTEM이 Basic Data | [GPT 전환](#gpt) | `1111` 및 `check_layout.py` 종료 코드 0 |
| 이미 이식용 ESP | [기존 ESP 확인](OPERATIONS.md#existing) | 원본과 변환 이력 확인, 검증한 복구본 확보. 중복 전환 금지 |
| 전송 실패·부팅 불가·Android 복귀 | [중단 및 원복](#restore) | 쓰기 종료, 현재 상태 재판독, 복구 경로 선택 |

**확인된 범위**　기존 Windows 파일이 있던 실기에서 SYSTEM 유형을 전환하고 양쪽 GPT를 대조했습니다. 이후 별도의 23H2 설치에서 521개 범위를 확인했고 6코어 초기 설정에 도달했습니다. 7코어 Windows는 그 뒤의 구성입니다. 순정 Odin 복구와 Android 부팅 성공 사례는 GPT 변경 **이전**입니다. 잠긴 순정에서 이 공개 빌드로 설치한 뒤 순정으로 돌아오는 전 과정은 실기 미검증입니다.

<a id="prepare"></a>
## 1. 잠금 해제 전에 준비할 것

1. 설정에서 모델, 통신사·판매 코드(CSC), 빌드 번호, 기저대역과 저장 용량을 적습니다. 다운로드 모드의 제품명과 부트로더 리비전도 확인합니다. `SM-N976B`, `N975` 계열, 다른 용량·배치에는 적용하지 마세요.
2. 사진·문서·앱 데이터·인증 수단을 별도 저장하고 실제로 열어 봅니다. 초기화 뒤 필요한 본인 계정과 2단계 인증 수단을 확인합니다. 나중에 TWRP에서 얻는 덤프의 시점은 이미 초기화 이후입니다.
3. 본인 모델·CSC와 리비전에 맞는 정식 **BL / AP / CP / CSC** 한 세트와 Windows 복구 PC, USB 드라이버, 호환 케이블을 준비합니다. 파일 출처와 무결성을 확인합니다. [부트로더 하위 버전 제한](https://docs.samsungknox.com/admin/fundamentals/whitepaper/samsung-knox-mobile-security/system-security/hw-backed-security/)을 확인하세요. 프로젝트 관측 조합은 `N976NKSU2HXJ2`와 TWRP `3.7.0_9-1`입니다. 이 버전으로 무조건 내리지 마세요.
4. [빌드 안내](../README.ko.md)에서 본인이 준비한 Windows 11 23H2 ARM64 원본과 LineageOS d2x BOOT 템플릿으로 **`matched.json`까지** 먼저 만듭니다. LineageOS 자체를 설치할 필요는 없습니다. 아직 GPT가 Basic Data라면 빌드 안내의 ESP 검사는 [3단계](#gpt) 뒤에 수행합니다. PC에서 파일을 만드는 데 단말은 필요 없습니다.
5. 첫 설치의 과거 조건에 가까운 경로는 `control`입니다. `-SerialKd`와 `-G76JTranslation`을 빼고 `--profile control` 및 `--omit battery --omit mali`를 사용합니다. 후기 `g76j` 예제는 KD1용 VBUS 없는 UART와 디버거가 필요합니다. 두 경로 모두 새 조합이며 처음부터 7코어로 OOBE를 마친 실기 기록은 없습니다. [구성 차이](../control/)를 확인하세요.

### 부트로더와 별도 복구 환경

- [LineageOS의 d2x 키 조합](https://github.com/LineageOS/lineage_wiki/blob/main/_data/devices/d2x.yml)과 [Exynos 사전 절차](https://github.com/LineageOS/lineage_wiki/blob/main/_includes/templates/device_specific/before_recovery_install_samsung_exynos9xxx.md)를 먼저 읽습니다. Wi-Fi에 연결하고 설정 → 휴대전화 정보 → 소프트웨어 정보 → 빌드 번호를 여러 번 눌러 개발자 옵션을 연 뒤 OEM 잠금 해제 가능 여부를 확인합니다.
- 전원을 끄고 볼륨 위·아래를 함께 누른 채 PC USB를 연결합니다. **기기에 표시되는** 잠금 해제 메뉴와 초기화 경고를 확인하고 본인 단말에서만 진행합니다. Android 초기 설정 후 다시 네트워크에 연결해 잠금 해제 상태가 유지되는지 확인합니다. OEM 메뉴가 없거나 계정·조직·기기 정책이 허용하지 않으면 중단합니다.
- [Team Win의 d2x 설치 안내와 지원 글](https://twrp.me/samsung/samsunggalaxynote10plus5G.html)에서 **현재 펌웨어와 맞는 recovery 및 AVB/vbmeta 조건**을 확인합니다. 순정 검증 상태에서 TWRP만 기록하면 부팅이 막힐 수 있습니다. 과거 단말은 vbmeta 준비와 TWRP 재설치를 거쳤으나 정확한 플래그 조합은 검증하지 못했습니다. 이 저장소는 범용 vbmeta 파일을 제공하지 않습니다. 해당 버전의 선행 조건을 확인할 수 없으면 여기서 멈춥니다.
- [d2x 배포 목록](https://dl.twrp.me/d2x/)에서 같은 버전을 확인합니다. 기록에 남은 `twrp-3.7.0_9-1-d2x.img.tar`의 SHA-256은 `35b127dc2cd4ed9775612c25daf677cfed92e57c89ed896d76a1b066c4b83e74`입니다. Odin용 recovery TAR는 지원 지침에 따라 AP/PDA에 지정합니다. Windows `BOOT.tar`와 혼동하지 마세요. PIT 지정과 Re-Partition은 사용하지 않습니다.
- PC USB를 연결한 상태에서 재시작 직후 볼륨 위와 측면 전원 버튼으로 recovery에 진입합니다. 정상 부팅 경로에 의존하지 않고 TWRP와 다운로드 모드로 각각 다시 들어갈 수 있어야 합니다. TWRP의 Wipe나 Format Data는 Windows 설치 절차에 포함되지 않습니다.

<a id="backup"></a>
## 2. 내 단말을 식별하고 백업하기

[현장 명령 A–B](OPERATIONS.md#capture)의 Linux 예제로 확인합니다. PC의 `/dev/sda`는 절대 대상이 아닙니다. 아래 노드는 **TWRP 안에서만** 관측한 값입니다. 실제 별칭·노드·범위가 하나라도 다르면 멈춥니다.

| 파티션 | LUN0 노드 | 시작 LBA | 블록 수 | 전환 전 백업 바이트 | Windows 사용 범위 |
| --- | --- | ---: | ---: | ---: | ---: |
| BOOT | `sda14` | 27,264 | 14,080 | 57,671,680 | 전체 55 MiB |
| SYSTEM | `sda26` | 96,768 | 1,582,080 | 6,480,199,680 | 앞 1 GiB |
| USERDATA | `sda34` | 2,236,928 | 60,237,824 | 246,734,127,104 | 앞 64 GiB |

- 논리 블록은 4,096바이트, LUN0 전체는 255,902,875,648바이트입니다. 세 파티션의 원본만 약 236 GiB입니다. PC 저장 공간은 백업, 설치 파일, 재판독본, 별도 복사본까지 계산합니다. FAT32는 대용량 파일 보관에 적합하지 않습니다.
- 백업 시각, 모델·식별 정보, 펌웨어, 원본 해시와 파티션 표를 묶어 암호화된 외부 저장소 두 곳에 보관합니다. 복구용 recovery·vbmeta 상태와 기기별 EFS·모뎀 자료도 본인 복구 절차에 맞게 따로 보존합니다. 원본 덤프나 식별값은 이슈에 올리지 않습니다.
- HXJ2 CSC에서 확인한 `D2X_KOR_SINGLE.pit`는 6,620바이트, 44개 항목입니다. SYSTEM의 PIT 레코드 인덱스 35, identifier 26, 시작 `0x17A00`, 길이 `0x182400`을 확인합니다. USERDATA의 count 0은 남은 공간을 뜻합니다. 실제 크기는 GPT와 sysfs로 측정합니다. CSC 안의 예시 PIT와 현재 기기의 PIT를 동일시하지 마세요. PIT의 지정 범위가 다르거나 현재 배치를 확인할 수 없으면 중단합니다.

<a id="gpt"></a>
## 3. SYSTEM 유형만 전환하기

Windows의 EFI 시스템 파티션(ESP)으로 기존 SYSTEM을 사용합니다. 삭제·신설·이동·크기 변경·포맷은 없습니다. **유형만 바꿔도 FAT32나 Windows가 생기지 않습니다.** GPT 작업과 다음 단계의 이미지 전송을 분리합니다.

| 항목 | 유지하거나 변경할 값 |
| --- | --- |
| 26번 기존 유형 | `EBD0A0A2-B9E5-4433-87C0-68B6B72699C7`, Microsoft Basic Data |
| 26번 새 유형 | `C12A7328-F81F-11D2-BA4B-00A0C93EC93B`, ESP |
| 유지 | 고유 GUID·이름·속성·범위, 디스크 GUID, 나머지 엔트리, 보호 MBR |
| 재계산 | 주·백업 각각 16 KiB 배열 CRC32 및 헤더 CRC32. 해당 기기의 HeaderSize 512 유지 |

[현장 명령 C–D](OPERATIONS.md#plan)에서 `plan.py`를 실행합니다. 원본 두 파일로 계획을 만들고 각 단계의 **기대 상태와 실측 상태**를 비교합니다. 파일만 처리하며 유효한 원본과 34개 엔트리, HIDDEN1의 숨김 규칙 32개를 요구합니다. 다른 구조는 수리하지 않습니다.

[UEFI의 GPT 갱신 순서](https://uefi.org/specs/UEFI/2.9_A/05_GUID_Partition_Table_Format.html)에 맞게 백업 사본부터 처리합니다. **B → H → P → M** 순으로 한 번에 한 섹터만 바꿉니다. 각 단계에서 플러시, 해당 섹터, 양쪽 전체 덤프가 모두 일치해야 계속합니다. 끝나면 `1111`과 `complete_match: true`를 각각 확인합니다. 중간 상태에서 파티션 재검색, 재부팅, Odin, 자동 GPT 복구를 실행하지 마세요.

<a id="install"></a>
## 4. Windows 세트 전송과 첫 부팅

1. 전송 전 [오프라인 설치·검증](../README.ko.md) 결과와 `matched.json`을 다시 확인합니다. 드라이버는 이미 USERDATA에 설치돼 있어야 합니다. 개발용 인증서와 테스트 서명을 사용하는 실험 환경입니다.
2. [현장 명령 E–F](OPERATIONS.md#images)의 대상·길이와 [실기 전송표](../DEPLOYMENT.md)를 대조합니다. **USERDATA 512개 → SYSTEM 8개 → BOOT 1개** 순서입니다. 앞의 520개를 판독 확인하기 전에는 BOOT를 바꾸지 않습니다. Windows가 쓰지 않는 뒤쪽 공간은 지우지 않습니다.
3. 부팅 전 직접 읽은 새 파일로 `readback.py`를 실행합니다. 단말에서 읽은 세 이미지의 전체 해시와 521개 구간은 `matched.json`의 값과, 양쪽 GPT와 PMBR는 전송 직전에 읽은 기기 덤프와 일치해야 합니다. 그 전에는 TWRP에 머뭅니다. 실패 시 아래 중단 절차로 갑니다.
4. KD1을 선택했다면 USB 판독과 모든 작업이 끝난 뒤 VBUS 없는 UART와 디버거를 먼저 연결합니다. 사용자가 직접 TWRP의 **Reboot → System**을 선택합니다. 초기 설정(OOBE), 터치, 바탕화면, [UFS 서비스와 실제 선택된 드라이버](../DEPLOYMENT.md)를 구분해 확인합니다. 6코어 실기에서는 TWRP 직후 터치가 안 됐으나 냉간 부팅에서 동작했습니다. 원인은 확인되지 않았습니다. 터치 실패 하나로 GPT를 다시 쓰지 마세요.

<a id="restore"></a>
## 5. 멈췄을 때와 Android로 돌아갈 때

| 현재 상태 | 조치 |
| --- | --- |
| 변경 전 | 백업·복구 조건을 보완합니다. GPT가 `0000`이어도 Android 파일 내용의 무결성은 별도로 확인합니다. |
| GPT 기록 중 중단 | 쓰기 종료를 확인하고 새 양쪽 덤프를 확보합니다. [상태별 원복표](OPERATIONS.md#rollback)와 정확히 일치할 때만 원래 섹터 복원을 검토합니다. |
| Windows 이미지 일부만 기록 | TWRP에 머물고 해당 작업이 완전히 끝났는지 확인합니다. 계속 설치할 경우 같은 파일 세트로 처음부터 다시 읽어 대조합니다. Android로 돌아가려면 아래 절차가 필요합니다. |
| 알 수 없는 GPT, 불확실한 쓰기, 복구 환경 상실 | 추가 기록·초기화·재부팅을 멈춥니다. 두 사본과 오류 기록을 보존하고 [삼성전자서비스](https://www.samsungsvc.co.kr/) 등 복구 전문가에게 현재 상태를 알립니다. |

### 순정 Android로 새로 설치하는 경로

**GPT, 시스템 소프트웨어, 개인 자료는 따로 복구합니다.** 다음은 기존 실험을 바탕으로 한 복구 계획입니다. 전환 뒤 순정 회복의 실기 보증은 없습니다.

1. Windows가 동작하면 필요한 파일을 먼저 다른 저장장치에 복사합니다. 정상 종료 후 독립 TWRP로 진입합니다. 현재 모델, 디스크, 점유, 양 끝 덤프와 보관한 원본의 관계를 다시 확인합니다.
2. [원복표](OPERATIONS.md#rollback)에 따라 **본인 원본 GPT**를 복원합니다. 양쪽 덤프가 최초 백업과 바이트 단위로 일치하고 `0000`인지 확인합니다. 이때 `check_layout.py`가 ESP 요구로 거부하는 것은 예상한 결과입니다. 아직 System으로 부팅하지 마세요.
3. GPT가 정상이고 다운로드 모드 진입이 가능할 때만 호환되는 정식 복구 절차로 이동합니다. Odin으로 순정 전체 패키지를 사용하는 경우 제품명·리비전·CSC와 연결 포트를 다시 확인하고 같은 릴리스의 `BL_…`, `AP_…`, `CP_…`, `CSC_…`를 각 슬롯에 지정합니다. AP는 **순정 AP**입니다. 이 경로는 데이터 초기화를 전제로 하며 `HOME_CSC`의 기존 데이터 보존에 의존하지 않습니다. PIT 탭, Re-Partition, NAND Erase는 사용하지 않습니다. [HXJ2 패키지 구성 예시](https://samfrew.com/download/Galaxy__Note10%2B__5G__/qf8O/KTC/N976NKSU2HXJ2/N976NOKR2HXJ2)는 통신사 선택 지시가 아닙니다.
4. 순정 복구가 완료되고 PASS가 확인돼야 다음으로 넘어갑니다. 실패하면 오류와 진행 단계를 보존합니다. 순정 recovery에서 데이터 초기화가 요구되면 자료 백업과 순정 복구 완료를 다시 확인한 뒤 기기 안내를 따릅니다. 정식 Android 초기 설정, 모델·저장 용량·통신·Wi-Fi·터치·재부팅을 확인한 후 사용자 자료를 복원합니다.
5. 이 절차에 부트로더 재잠금은 포함하지 않습니다. 변형된 이미지나 검증 상태가 남은 채 재잠그지 마세요. 펌웨어 설치만으로 GPT 유형까지 복구된다고 가정하지 마세요. 정식 복구 후 GPT를 읽을 수 없다면 재확인은 미실시로 남깁니다.

### 실험 직전 상태 또는 이전 Windows로 돌아가는 경우

- 같은 시점의 **전체** 파티션 백업이 있고 당시 부트 체인·암호화 상태를 보존했을 때만 그 세트로 돌아갑니다. 먼저 해당 상태의 GPT를 확인하고 USERDATA·SYSTEM의 원래 전체 길이를 복원해 대조한 뒤 BOOT를 마지막으로 확인합니다. Windows용 64 GiB·1 GiB 길이를 전체 복구에 쓰면 남는 영역이 있습니다. 잠금 해제 후의 백업은 공장 출하 상태를 재현하지 못하며 암호화 키 손실 시 데이터가 열리지 않을 수 있습니다.
- 이전 Windows 세트로 돌아가려면 그 세트의 ESP 유형과 동일한 볼륨·드라이버·BOOT를 유지합니다. 이 경우 Android용 `0000` 복원을 실행하지 않습니다. [이전 Windows 복귀 주의점](../DEPLOYMENT.md)을 참고하세요.
