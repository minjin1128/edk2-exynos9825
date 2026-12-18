# SM-N976N 적용 범위와 복구 · Device handoff

[순정 출발](stock/README.ko.md) · [Stock Android](stock/) · [현장 명령과 대조표](stock/OPERATIONS.md) · [파일 생성](README.ko.md) · [Build guide](README.md) · [Evidence](VALIDATION.md)

> [!CAUTION]
> **기존 Android와 사용자 데이터가 사라질 수 있습니다.** 검증된 복구 환경과 전체 백업이 없다면 여기서 중단하세요. 설치 이미지를 다시 만드는 과정과 기기의 원래 데이터를 복원하는 과정은 별개입니다.

## 적용 전 확인

1. 예비 단말의 모델이 한국판 **SM-N976N**인지, 사용자 제작 BOOT를 허용하는 상태인지, BOOT를 사용할 수 없을 때도 별도 복구 환경에 진입할 수 있는지 확인합니다. 과거 실기 전송은 USB로 연결한 TWRP에서 수행했습니다. 순정 상태라면 [복구 환경 준비와 GPT 전환](stock/README.ko.md)부터 확인합니다.
2. 대상 식별과 파티션 해석을 독립적으로 확인합니다. [GPT 검사](check_layout.py)는 동일 시점의 LUN0 양 끝 덤프, 4Kn, PMBR, 양쪽 GPT CRC, 34개 레이아웃과 HIDDEN1의 Android 숨김 32건을 확인합니다. 원래 SYSTEM이 Basic Data인 경우 ESP가 필요한 이식용 레이아웃과 다릅니다. 검사 실패, PIT 불일치, 대상 혼동, 파티션이 마운트된 상태, 점유자 존재 또는 전원 불안정 시 진행하지 않습니다.
3. **원래 BOOT, SYSTEM, USERDATA 전체 및 기기별 복구 자료**를 단말 외부에 별도로 보관하고 무결성과 복원 방법을 확인합니다. 다른 사람의 GPT나 장치 식별 자료를 사용하지 않습니다. 기존 복구용 BOOT와 SYSTEM만 보관하면 교체한 USERDATA는 되살릴 수 없습니다.
4. `matched.json`의 `profile`, `serial_kd`, `template`, `packages`와 서명 인증서를 확인합니다. 생성 이후 파일이 움직였거나 변경되었다면 [최종 검사](verify.py)를 새로운 출력 이름으로 다시 실행합니다. `hardware_verified: false`는 정상입니다. `alternate-d2x-unverified`는 보존 템플릿과 다른 별도 개발 후보입니다.
5. KD1은 UART1, 115200 baud, 부팅 전부터 VBUS 없는 UART 연결을 전제로 합니다. 이 프로파일은 연결 자동 감지나 핫플러그 전환을 제공하지 않습니다. 장비가 없다면 [6코어 구성](control/)으로 별도 세트를 만드세요. 일반 USB 충전 케이블을 UART 디버그 케이블로 취급하지 않습니다.

[기기와 점유 확인](stock/OPERATIONS.md#capture)에서 TWRP의 `/data`와 `/cache` 사용 여부도 확인합니다. 사용 중인 볼륨은 정상 해제하고 모든 프로세스의 마운트, 열린 블록 장치, holders와 swap을 다시 확인해야 합니다.

## 실기에서 사용한 순서

과거 23H2 전송은 7개 구간을 확인한 뒤 8번째 결과가 불확실해 중단됐습니다. 기존 작업 종료를 확인하고 처음부터 다시 대조해 521개 구간, 총 69,850,890,240바이트를 확인했습니다. 마지막에 GPT 양쪽과 보호 MBR도 전송 전과 같았습니다. [전송 절차](stock/OPERATIONS.md#images)는 이 기록을 바탕으로 하며 새 공개 빌드의 실기 결과는 별도로 확인해야 합니다.

전송은 소유자가 자신의 복구 환경에서 수행합니다. **세 파일을 한꺼번에 플래시하지 마세요.** 이름으로 확인한 각 파티션의 시작점을 기준으로 아래 길이만 취급합니다. `matched.json`의 `offset`과 `bytes` 단위는 바이트입니다. LUN 전체 기준 주소로 해석하면 안 됩니다. 각 범위는 먼저 단말에서 읽어 SHA-256을 비교하고, 일치하지 않은 경우에만 해당 범위를 교체한 다음 플러시하고 다시 읽어 확인합니다.

| 순서 | 대상 | 원본 | 확인해야 하는 길이 | 128 MiB 기준 |
| --- | --- | --- | ---: | ---: |
| 1 | USERDATA | `USERDATA.img` | 68,719,476,736 | 512 |
| 2 | SYSTEM | `SYSTEM.img` 또는 SYSTEM.tar 안의 `system.img` | 1,073,741,824 | 8 |
| 3 | BOOT | BOOT.tar 안의 `boot.img` | 57,671,680 | 1 |

- VHDX, ISO, TAR 컨테이너 자체를 raw로 전송하지 않습니다. NTFS sparse 파일의 빈 구간은 0으로 읽히며 대상의 옛 바이트까지 모두 대조해야 합니다. 실제 USERDATA의 64 GiB 뒤와 SYSTEM의 1 GiB 뒤는 이 계획에서 제외됩니다.
- 앞의 두 볼륨을 확인한 뒤에만 BOOT로 넘어갑니다. 자동 재부팅, 전체 파티션 사전 삭제, 재파티션과 다른 파티션 동시 전송은 사용한 절차에 포함되지 않습니다. 사용 중인 도구가 위 범위와 재판독을 보장하는지 알 수 없다면 중단합니다.
- `BOOT.tar`와 `SYSTEM.tar`는 각각 단일 파일을 담은 USTAR입니다. Odin에서 특정 옵션을 선택하면 범위 보존이나 재판독까지 될 것이라고 가정하지 않습니다. 단말에 직접 쓰는 프로그램은 이 저장소에 포함하지 않습니다.

복구 환경에서 **부팅 전에 새로 읽은** 세 범위의 정확한 길이만 파일로 보관했다면 독립적으로 대조할 수 있습니다. 원본 파일을 다시 입력하면 단말 확인을 대신할 수 없습니다. Windows가 시작된 뒤에는 파일시스템의 정상적인 쓰기로 해시가 바뀔 수 있습니다.

~~~sh
python3 -B device/readback.py --plan /private/matched.json \
  --userdata /private/readback/userdata.raw \
  --system /private/readback/system.raw \
  --boot /private/readback/boot.raw
~~~

## 중단과 복구

GPT 조정 중 멈췄다면 [두 사본의 상태별 원복표](stock/OPERATIONS.md#rollback)를 사용합니다. [순정 Android 복구](stock/README.ko.md#restore)와 이전 Windows 복귀에는 서로 다른 GPT 상태와 파일이 필요합니다.

- 연결 해제, 시간 초과, 플러시 또는 재판독 실패가 있으면 현재 범위를 미확인으로 표시하고 전송을 멈춥니다. BOOT를 바꾸거나 정상 부팅으로 넘어가지 않습니다. 오류·범위·해시를 보존합니다.
- 기존 작업의 종료와 복구 환경 상태를 확인한 뒤 모델·대상·GPT·점유 여부를 다시 검사합니다. 이전 완료 오프셋을 신뢰하지 않고 처음부터 재판독합니다. 확인된 동일 세트의 불일치 범위만 다시 취급합니다.
- 이전 설치로 돌아가려면 그 시점의 USERDATA 및 SYSTEM을 복구한 뒤 대응하는 BOOT를 마지막으로 복원합니다. Windows 버전과 드라이버가 다른 BOOT를 섞지 않습니다. 이전 유지보수 PE의 `SEC85.ID` 전용 수리 메뉴는 새 `N976N23H2.ID` 설치에 맞지 않습니다. NVOB 실험과 G76J Windows는 서로 다른 ACPI 계약입니다.
- 복구 경로나 저장장치 상태가 불명확하면 추가 쓰기를 멈추고 백업과 오류 기록을 보존합니다.

## Windows 첫 진입

과거 6코어 초기 설정에서 TWRP 재시작 직후에는 터치가 동작하지 않았고 이후 냉간 부팅에서는 동작했습니다. 원인은 확인하지 못했습니다. 먼저 OOBE, 바탕화면 진입, 터치와 버튼 반응을 각각 기록합니다. Windows 관리자 PowerShell에서 다음 명령으로 실제 선택된 드라이버와 서비스 상태를 읽을 수 있습니다.

~~~powershell
Get-CimInstance Win32_ComputerSystem | Select-Object NumberOfLogicalProcessors
Get-CimInstance Win32_SystemDriver -Filter "Name='N976nUfs'" | Select-Object Name,State,StartMode,PathName
Get-CimInstance Win32_PnPSignedDriver |
    Where-Object DeviceID -Match '^ACPI\\(NNUF0078|NNTC009[12]|NNBK0090|NNBT0089|N97W0005|N97G0004)\\' |
    Select-Object DeviceName,DeviceID,DriverVersion,InfName
~~~

UFS는 부팅에 필요합니다. 설치 전에 주입한 HIDDEN1이 정상적으로 선택됐는지 확인합니다. GPIO·터치 등은 [버전 표](drivers/)와 대조합니다. 장치 노출과 드라이버 선택만으로 Wi-Fi 송수신, 배터리 충전, GPU 가속을 판정할 수 없습니다. 원본 WIM의 OOBE 네트워크·계정 요구 사항도 별도로 적용됩니다.

## English operator checklist

1. Use an already prepared SM-N976N with independent recovery and a verified full backup. The process can destroy Android and all user data. Do not use a different model, a mounted partition or another device's identity. Preserve the original matched BOOT, SYSTEM, USERDATA, GPT, PIT and recovery material privately.
2. Run `python3 -B device/check_layout.py --first FIRST.bin --last LAST.bin` on existing, matching raw LUN0 edge snapshots (1 MiB each, or 24 KiB and 20 KiB). Only exit code 0 matches the recorded 4Kn layout and all 32 hiding rules. Inspect the actual target and PIT separately. For a Basic Data SYSTEM review the [stock conversion and rollback guide](stock/) first. This checker expects an ESP. Stop on any discrepancy.
3. Verify local inputs with `verify.py`. Check `matched.json` against your intended CPU, UART and driver profile. KD1 expects a VBUS-free UART connection from boot on serial port 1 at 115200 baud. There is no automatic mux switching.
4. The historical operator used TWRP over USB. Follow **the table in order**, with offsets relative to each named partition. Use a bounded recovery tool that reads, compares, writes only changed ranges, flushes and reads back each range. Include logical zeros. Leave the rest of each partition untouched. Never send archive headers or a VHDX as raw data. Confirm both volumes before changing BOOT. No GPT/PIT modifications or automatic reboot belong to this transfer.
5. Before first boot, compare fresh exact-length device readbacks with `readback.py` as shown above. On any partial failure, stay in recovery, stop writes and preserve logs. Recheck the target and re-read all ranges from the beginning. Restore the original volumes as a matched set, BOOT last. A BOOT backup alone cannot recover replaced data.
6. After setup, use the read-only PowerShell checks above to confirm CPU enumeration, the boot storage service and selected driver versions. Record touch, keys and networking independently.
