# SM-N976N 작업 대조표 · Operator reference

[순정부터 읽기](README.ko.md) · [English start](README.md) · [설치 파일 만들기](../README.ko.md)

> [!CAUTION]
> Linux PC와 휴대전화의 장치를 혼동하면 PC 또는 휴대전화의 데이터를 잃습니다. `/dev/block/sda`는 여기서 **TWRP 안의 UFS LUN0**만 가리킵니다. 표와 실제 기기가 다르면 중단하세요. 모든 예제는 단계별 확인용입니다. 문서 전체를 스크립트로 실행하지 마세요.
>
> Work on an owned, unlocked SM-N976N in independent recovery. Never target a PC disk. The examples use Ubuntu, Bash, Python 3.10+ and current Android Platform Tools. The write form is a manual specification. No device writer is bundled. Stop on any error, unverified prerequisite or unexpected output.

<a id="capture"></a>
## A. 기기와 점유 확인 · Identify and isolate

저장소 루트에서 **새 Bash 세션**을 사용합니다. `D`는 저장소 밖에 충분한 용량을 둔 암호화된 PC 저장소입니다. `adb devices -l`에서 본인 기기의 일련번호를 선택합니다. 사진·로그를 공유하기 전 일련번호를 가리세요. [ADB 대상 선택](https://developer.android.com/tools/adb) · [바이너리 출력과 셸 옵션](https://android.googlesource.com/platform/packages/modules/adb/+/refs/heads/main/docs/user/adb.1.md)

~~~bash
umask 077
set -o noclobber
set -o pipefail
D="$HOME/n976n-private/rehearsal-01"
mkdir -p "$(dirname "$D")" || exit 1
mkdir "$D" || exit 1
df -h "$D" || exit 1
adb devices -l || exit 1
read -r -p 'Recovery serial: ' SERIAL < /dev/tty || exit 1
phone() { adb -s "${SERIAL:?Select the recovery serial}" "$@"; }
phone get-state || exit 1
phone features || exit 1
phone shell -T -n '
  set -e
  id -u
  getprop ro.twrp.version
  getprop ro.bootloader
  getprop ro.product.device
  test -x /sbin/recovery && echo recovery-binary
  blockdev --getss /dev/block/sda
  blockdev --getsize64 /dev/block/sda
  for d in /dev/block/by-name /dev/block/platform/*/by-name; do
    for n in BOOT boot SYSTEM system USERDATA userdata; do
      if [ -e "$d/$n" ]; then echo "$d/$n"; readlink -f "$d/$n"; fi
    done
  done
  for n in sda14 sda26 sda34; do
    echo "$n"; cat /sys/class/block/$n/start /sys/class/block/$n/size
  done
  cat /proc/self/mountinfo /proc/swaps
  for n in /sys/class/block/sda /sys/class/block/sda[0-9]*; do
    echo "$n"; cat "$n/dev"; ls -A "$n/holders"
  done'
~~~

- `recovery`, `shell_v2`, UID `0`, TWRP 버전, `recovery-binary`, `N976N…`, `d2x` 또는 `d2xks`, `4096`, `255902875648`을 각각 확인합니다. `ro.bootmode` 하나로 판정하지 않습니다. 이름별 모든 별칭의 실제 경로가 같은 노드를 가리켜야 합니다.
- sysfs `start / size`는 **512바이트 단위**입니다. `sda14`는 `218112 / 112640`, `sda26`은 `774144 / 12656640`, `sda34`는 `17895424 / 481902592`입니다. 4Kn GPT LBA와 비교할 때 둘 다 8로 나눕니다.
- 위 명령은 1차 확인입니다. TWRP Mount에서 Data·System·Cache 등 사용 중인 관련 볼륨을 정상 해제하고 MTP·자동 마운트·다른 ADB 세션을 중지합니다. 강제·지연 언마운트를 사용하지 않습니다. 과거 `/data`와 `/cache` 사용이 각각 사전검사를 막았습니다.
- GPT 작업 전과 매 기록 직전에 `sda`와 `sda1`부터 `sda34`까지 35개 노드의 major:minor를 확인합니다. 각 PID의 `/proc/PID/mountinfo` 3번째 필드, `/proc/PID/fd`의 블록 장치와 `fdinfo`의 열기 플래그, `holders`, `/proc/swaps`를 확인합니다. 쓰기 마운트나 열린 쓰기 핸들, 점유자, 활성 swap, 판독 실패가 있으면 중단합니다. 세 대상 볼륨은 읽기 전용 마운트도 해제합니다. 다른 프로세스가 언제든 열 수 있다면 작업하지 않습니다.
- Require an exact serial, root recovery transport, bootloader product, board, all three aliases and geometry. Check every mount namespace, open block writers, holders and swap before every write. The shell listing alone cannot establish exclusivity. No forced unmount or simultaneous Odin session.

## B. 덤프와 전체 백업 · Capture the original

ADB v2 셸의 `-T`를 사용해 PTY 변환을 막고 오류 출력은 분리합니다. `2>&1`로 합치지 않습니다. `first.bin`에는 보호 MBR도 포함됩니다. PC에 새 파일로만 보관하세요. 함수가 실패한 폴더는 재사용하지 않습니다.

~~~bash
capture_edges() (
  set -eu
  mkdir "$1" || exit 1
  phone shell -T -n 'dd if=/dev/block/sda bs=4096 count=6' > "$1/first.bin" || exit 1
  phone shell -T -n 'dd if=/dev/block/sda bs=4096 skip=62476283 count=5' > "$1/last.bin" || exit 1
  test "$(stat -c %s "$1/first.bin")" = 24576 || exit 1
  test "$(stat -c %s "$1/last.bin")" = 20480 || exit 1
  (cd "$1" && sha256sum first.bin last.bin > SHA256SUMS)
)
capture_edges "$D/stock" &&
capture_edges "$D/second" &&
cmp "$D/stock/first.bin" "$D/second/first.bin" &&
cmp "$D/stock/last.bin" "$D/second/last.bin" &&
echo 'Two matching captures'
~~~

표시가 없으면 중단합니다. 다음은 **변경할 세 파티션 전체**를 같은 시점에 별도 파일로 보관하는 예제입니다. 세 파티션 외 복구 자료와 사용자 백업은 [준비 절차](README.ko.md#backup)를 따릅니다. PC에 충분한 공간이 있는지 먼저 확인합니다. 호스트 파일 길이와 두 번째 단말 전체 판독의 SHA-256을 대조합니다.

~~~bash
backup_one() (
  set -eu
  case "$1:$2" in
    sda14:57671680|sda26:6480199680|sda34:246734127104) ;;
    *) exit 1 ;;
  esac
  file="$D/full/$1.raw"
  phone shell -T -n "dd if=/dev/block/$1 bs=1048576" > "$file" || exit 1
  test "$(stat -c %s "$file")" = "$2" || exit 1
  remote=$(phone shell -T -n "sha256sum /dev/block/$1") || exit 1
  local_sum=$(sha256sum "$file") || exit 1
  test "${remote%% *}" = "${local_sum%% *}" || exit 1
  printf '%s  %s.raw\n' "${local_sum%% *}" "$1" > "$file.sha256"
)
mkdir "$D/full" &&
backup_one sda14 57671680 &&
backup_one sda26 6480199680 &&
backup_one sda34 246734127104 &&
(cd "$D/full" && sha256sum -c *.raw.sha256)
~~~

Copy the full backups, edge snapshots and checksums to independent private storage. Verify the copies there as well. A TWRP file-level backup or three Windows-sized prefixes cannot replace the original raw partitions. A recovery snapshot taken **after** unlocking cannot recover data removed by the unlock.

<a id="plan"></a>
## C. PC에서만 변경 범위 계산 · Offline rehearsal

다음 명령은 위의 **24 KiB + 20 KiB** 파일 쌍을 사용합니다. 1 MiB 덤프를 갖고 있다면 동일 시점의 앞 파일에서 처음 24,576바이트, 뒤 파일에서 마지막 20,480바이트만 새 파일로 추출합니다. `--original`은 전 과정에서 보존하는 단 한 쌍입니다. 설치 후 다시 덤프한 것을 이 자리에 넣지 마세요.

~~~bash
plan_gpt() { python3 -B device/stock/plan.py --original "$D/stock" "$@"; }
(cd "$D/stock" && sha256sum -c SHA256SUMS) &&
plan_gpt --out "$D/plan" &&
(cd "$D/plan" && sha256sum -c SHA256SUMS) &&
plan_gpt --observed "$D/second" --expect 0000 &&
plan_gpt --observed "$D/plan/esp" --expect 1111 &&
python3 -B device/check_layout.py --first "$D/plan/esp/first.bin" --last "$D/plan/esp/last.bin"
~~~

`plan/original`과 `plan/esp`에 각각 양 끝 파일과 `B.bin`, `H.bin`, `P.bin`, `M.bin`이 생깁니다. `SHA256SUMS`가 없거나 12개 해시가 모두 맞지 않으면 사용하지 않습니다. 이 단계의 `1111`은 계산한 파일입니다. 아직 기기에 변화가 없습니다. 최초 백업과 해시를 신뢰할 수 있는 오프라인 사본으로 고정합니다.

<a id="existing"></a>
### 이미 ESP인 단말 · Existing ESP

기존에 직접 전환했던 단말만 이 경로를 사용합니다. 새 작업 폴더로 A를 진행하고 B의 함수 정의만 불러옵니다. B의 `backup_one` 세 건과 해시 검사는 **현 시점**의 전체 파티션 백업으로 수행합니다. 현재 GPT는 `capture_edges "$D/current"`로 따로 보관하세요. 두 백업을 독립 저장소에서도 확인합니다.

1. 전환 이력과 기기 식별값을 확인한 뒤 최초 Basic Data 백업의 `first.bin`, `last.bin`, `SHA256SUMS`를 새 `$D/stock`에 복사합니다. 원본이나 이력이 없으면 중단합니다.
2. C의 `plan_gpt` 함수 정의와 아래 명령을 사용합니다. C의 `second` 검사와 D의 네 쓰기 행은 실행하지 않습니다. 새 실측 두 건 모두 계산한 `1111`과 일치할 때만 [E](#images)로 갑니다.

~~~bash
(cd "$D/stock" && sha256sum -c SHA256SUMS) &&
plan_gpt --out "$D/plan" &&
(cd "$D/plan" && sha256sum -c SHA256SUMS) &&
plan_gpt --observed "$D/current" --expect 1111 &&
capture_edges "$D/installed-gpt" &&
plan_gpt --observed "$D/installed-gpt" --expect 1111 &&
python3 -B device/check_layout.py --first "$D/installed-gpt/first.bin" --last "$D/installed-gpt/last.bin"
~~~

For a previously converted device, use a fresh A workspace and load the B and C function definitions separately. Make and verify current full backups and a `current` edge pair. Populate `stock` only from your own authenticated pre-conversion pair. Require both live captures to match the computed ESP. Skip the four writes in D. Stop if the history or original pair is missing.

The example validates the Basic Data source, two CRCs per copy, Samsung HeaderSize 512, PMBR, all slot identities including USERDATA, and the HIDDEN1 rules. It changes the type at byte `25 × 128 = 3200` of each entry array. The array CRC at header offset 88 and header CRC at 16 are recomputed. A type change preserves the unique GUID, extents, payload and PIT. Do not replace the disk label or create a new partition.

## D. GPT 네 섹터 · Four individual boundaries

**여기부터 실제 쓰기 위험이 있습니다.** B H P M 순서로 `0`은 원본, `1`은 ESP의 해당 섹터입니다. 각 행마다 아래 [한 구간 절차](#one)를 수행합니다. GPT에서만 LUN0 전체가 기준입니다. 한 행의 전·후 덤프는 `capture_edges`로 **매번 새로** 읽고 서로 다른 폴더에 보관합니다.

| 전 → 후 | 파일 | TWRP 대상 | 4Kn LBA | `count` |
| --- | --- | --- | ---: | ---: |
| `0000 → 1000` | `esp/B.bin` 백업 엔트리 | `/dev/block/sda` | 62476283 | 1 |
| `1000 → 1100` | `esp/H.bin` 백업 헤더 | `/dev/block/sda` | 62476287 | 1 |
| `1100 → 1110` | `esp/P.bin` 주 엔트리 | `/dev/block/sda` | 2 | 1 |
| `1110 → 1111` | `esp/M.bin` 주 헤더 | `/dev/block/sda` | 1 | 1 |

~~~bash
capture_edges "$D/pre-B" &&
plan_gpt --observed "$D/pre-B" --expect 0000
~~~

첫 행의 **기록 전**에 PC에서 확인할 값은 다음과 같습니다. `original/B.bin`이 지금 읽은 섹터와 같고 `esp/B.bin`이 다릅니다. 기록 후에는 새 이름으로 다시 판독해 `esp/B.bin`과 비교합니다. 다른 행에는 표의 해당 LBA와 파일을 사용합니다.

~~~bash
phone shell -T -n 'dd if=/dev/block/sda bs=4096 skip=62476283 count=1' > "$D/B-before.bin" &&
test "$(stat -c %s "$D/B-before.bin")" = 4096 &&
cmp "$D/plan/original/B.bin" "$D/B-before.bin" &&
sha256sum "$D/B-before.bin" "$D/plan/esp/B.bin"
~~~

[한 구간 규칙](#one)에 따라 첫 행만 처리한 뒤 검증하는 예제입니다. 나머지 행도 각각 전·후 폴더와 기대값을 해당 행에 맞춥니다. 중간 상태에서 한쪽 CRC는 일시적으로 불일치할 수 있습니다. 일반 검사기 대신 이 단계의 **전체 바이트**를 비교합니다.

~~~bash
capture_edges "$D/post-B" &&
plan_gpt --observed "$D/post-B" --expect 1000
~~~

네 번째 섹터까지 끝난 뒤 다음 검사에 모두 통과해야 합니다. 일반 GPT 자동 복구, 파티션 재검색 또는 재시작을 끼워 넣지 않습니다.

~~~bash
capture_edges "$D/installed-gpt" &&
plan_gpt --observed "$D/installed-gpt" --expect 1111 &&
python3 -B device/check_layout.py --first "$D/installed-gpt/first.bin" --last "$D/installed-gpt/last.bin"
~~~

<a id="one"></a>
### 한 구간 작업 규칙 · One bounded operation

아래는 실기에서 사용한 도구 동작을 한 구간 단위로 풀어 쓴 것입니다. **표기 형식이며 그대로 실행하는 스크립트가 아닙니다.** 복구 환경에서 직접 작업하는 사람이 한 행씩 판단합니다. 명령 하나만 떼어 실행하면 앞뒤 검증이 빠집니다. TWRP의 `dd`가 `conv=notrunc,fsync`를 지원하는지, `blockdev --flushbufs`와 `sha256sum`을 쓸 수 있는지 미리 확인합니다. 이 조건을 충족하는 전송 수단이 없으면 파일 실습에서 멈춥니다.

1. 작업 중인 명령이 없는지 확인합니다. A의 기기·점유 검사와 C의 원본·계획 해시 검사를 반복합니다. GPT는 D의 현재 행에서 요구한 두 사본 전체 상태, Windows 전송은 `1111`과 세 파티션 매핑을 재확인합니다.
2. 먼저 대상에서 해당 구간을 읽어 정확한 길이와 SHA-256을 확인합니다. Windows 이미지에서 이미 일치한 범위는 확인 기록만 남깁니다. GPT에서 기대한 이전 상태가 아니면 건너뛰지 말고 중단합니다.
3. 다르면 **딱 그 길이의 원본 파일 한 개**를 준비합니다. PC에서 원본 길이와 예정 해시를 대조합니다. TWRP의 `/tmp`가 RAM 기반이고 여유가 충분한지 확인하고 전용 빈 디렉터리에 전송합니다. `/data`, `/sdcard`, 대상 파티션은 임시 저장소로 사용하지 않습니다. `adb push` 성공 후에도 현지 파일의 길이와 해시를 다시 대조합니다.
4. RAM 전송 후 대상 노드의 현재 major:minor, 크기, 점유 상태와 범위를 직전에 다시 검사합니다. 양 끝을 다시 읽어 `--expect`로 작업 전 상태를 확인하고 대상 구간의 해시가 2번에서 읽은 값과 여전히 같은지 대조합니다. PC에 시각·대상·오프셋·길이·예상 해시·`미확인` 상태를 기록해 디스크에 동기화합니다. `seek + count`가 해당 작업의 상한을 넘으면 중단합니다. 아래 형식의 **기록 1회**와 플러시가 모두 성공해야 합니다.
5. 새로 읽은 구간의 길이·해시를 PC에서 비교합니다. GPT 작업은 추가로 양쪽 전체 덤프를 재검사합니다. 성공 시에만 완료로 기록하고 이 작업 전용 임시 파일을 정리합니다. 실패 시 기존 상태를 보존하고 [중단 절차](#rollback)를 따릅니다.

~~~text
PC → TWRP RAM     adb -s <SERIAL> push <ONE_CHECKED_FILE> <NEW_RAM_PATH>
TWRP              stat -c %s <NEW_RAM_PATH>
TWRP              sha256sum <NEW_RAM_PATH>
TWRP read         dd if=<VERIFIED_NODE> bs=4096 skip=<FIRST_BLOCK> count=<BLOCKS>
TWRP write once   dd if=<NEW_RAM_PATH> of=<VERIFIED_NODE> bs=4096 seek=<FIRST_BLOCK> count=<BLOCKS> conv=notrunc,fsync
TWRP flush        blockdev --flushbufs <VERIFIED_NODE>
TWRP re-read      dd if=<VERIFIED_NODE> bs=4096 skip=<FIRST_BLOCK> count=<BLOCKS>
~~~

After staging in RAM, reconfirm the exact device, open users, both GPT edges and the destination range's pre-write hash. Log the pending operation on the PC before issuing it. Do not continue past a failed write, flush or read. Read binary output over `phone shell -T -n` into a new PC file. Check command status, exact byte count and SHA-256. For GPT, compare the 4,096 bytes and **both complete edges** before proceeding. For payloads, compare the exact, partition-relative range and log its result. Use a new private RAM staging path for each change. Do not use a stale buffer. A successful flush and buffered readback cannot prove power-loss survival.

<a id="images"></a>
## E. Windows 세 파티션 · Transfer the matching Windows files

**전제**　`P`는 PC에서 대조를 마친 세트 폴더입니다. 아래는 `P/media`, `P/windows`, `P/packages`와 `P/matched.json`이 함께 있는 예제입니다. 빌드 PC에서 Linux로 옮길 때 `media/`와 `packages/` 전체, `windows/`의 `USERDATA.img`, `servicing.json`, `ntfs-primary.bin`, `ntfs-backup.bin`, 대조를 마친 `matched.json`의 이름·대소문자와 내용을 그대로 보존합니다. VHDX는 전송에 필요 없습니다. 옮긴 파일은 `verify.py`로 다시 검사합니다. 구간 파일 521개를 보관하려면 F의 재판독 공간 외에 65 GiB와 55 MiB가 더 필요합니다. `--out`은 새 경로를 사용합니다. 검증을 통과한 단일 멤버 TAR만 풀어냅니다.

~~~bash
P="$HOME/n976n-private"
python3 -B device/verify.py --media "$P/media" --packages "$P/packages" \
  --windows "$P/windows" --out "$D/matched.json" &&
python3 -B -c 'import json,sys,pathlib; a,b=[json.loads(pathlib.Path(p).read_bytes()) for p in sys.argv[1:]]; sys.exit(0 if a==b else "Different verified sets")' "$P/matched.json" "$D/matched.json" &&
tar -xOf "$P/media/BOOT.tar" boot.img > "$D/boot.img" &&
test "$(stat -c %s "$D/boot.img")" = 57671680
~~~

| 순서 | 파일 | 노드 | 첫 블록 계산 | 구간마다 블록 수 | 상한(끝 제외) |
| --- | --- | --- | --- | ---: | ---: |
| 1 | `windows/USERDATA.img` | `sda34` | `0…511 × 32768` | 32768 | 16777216 |
| 2 | `media/SYSTEM.img` | `sda26` | `0…7 × 32768` | 32768 | 262144 |
| 3 | 추출한 `boot.img` | `sda14` | `0` | 14080 | 14080 |

`matched.json`의 `readback_plan` 순서대로 진행합니다. `offset`과 `bytes`는 바이트이며 **각 파티션 처음에서 다시 0으로 시작**합니다. `FIRST_BLOCK = offset / 4096`, `BLOCKS = bytes / 4096`입니다. 둘 다 정수여야 합니다. GPT의 시작 LBA를 또 더하지 마세요. TAR, VHDX나 ISO 자체를 보내지 않습니다. NTFS sparse의 0 구간도 비교합니다.

예를 들어 `INDEX=511`은 `sda34`의 `16744448`번 블록, `512`는 `sda26`의 `0`번, `519`는 같은 노드의 `229376`번입니다. `520`은 `sda14`의 `0`번부터 14,080블록입니다.

다음은 첫 번째 USERDATA 구간을 **PC 파일로만** 잘라내는 예제입니다. `INDEX`는 전체 목록에서 0부터 520까지입니다. 해당 행이 맞는지 먼저 확인하고 한 번에 하나씩 [한 구간 작업 규칙](#one)을 적용합니다. 앞의 520개 확인이 끝나기 전에는 BOOT를 전송하지 않습니다.

~~~bash
INDEX=0
python3 -B - "$D" "$P" "$INDEX" <<'PY'
import hashlib, json, pathlib, sys
d, p = map(pathlib.Path, sys.argv[1:3])
i = int(sys.argv[3])
rows = json.loads((d / "matched.json").read_bytes())["readback_plan"]
if len(rows) != 521 or not 0 <= i < len(rows):
    raise SystemExit("Invalid index or plan")
if i < 512:
    name, src, start, size = "USERDATA", p/"windows/USERDATA.img", i << 27, 128 << 20
elif i < 520:
    name, src, start, size = "SYSTEM", p/"media/SYSTEM.img", (i-512) << 27, 128 << 20
else:
    name, src, start, size = "BOOT", d/"boot.img", 0, 55 << 20
r = rows[i]
if (r["partition"], r["offset"], r["bytes"]) != (name, start, size):
    raise SystemExit("Unexpected target range")
with src.open("rb") as f:
    f.seek(start)
    data = f.read(size)
if len(data) != size or hashlib.sha256(data).hexdigest() != r["sha256"]:
    raise SystemExit("Source does not match the plan")
with (d / f"range-{i:03}.bin").open("xb") as f:
    f.write(data)
print(i, name, "first_block", start//4096, "blocks", size//4096, r["sha256"])
PY
~~~

The first 512 ranges belong to USERDATA. The next eight start at **zero inside SYSTEM**. Check all 520 before touching BOOT. Each operation must use the partition node, never the parent LUN. The table above is for Windows installation only.

## F. 재부팅 전 대조 · Read back before boot

이 단계는 과거 실기의 구간별 판독에 더한 독립 검사입니다. 빈 공간이 66 GiB 이상인 PC에서 실행합니다. 원본 이미지나 이전 세션의 판독본을 넣지 않습니다.

~~~bash
mkdir "$D/after" &&
phone shell -T -n 'dd if=/dev/block/sda34 bs=1048576 count=65536' > "$D/after/userdata.raw" &&
phone shell -T -n 'dd if=/dev/block/sda26 bs=1048576 count=1024' > "$D/after/system.raw" &&
phone shell -T -n 'dd if=/dev/block/sda14 bs=1048576 count=55' > "$D/after/boot.raw" &&
python3 -B device/readback.py --plan "$D/matched.json" \
  --userdata "$D/after/userdata.raw" --system "$D/after/system.raw" \
  --boot "$D/after/boot.raw" &&
capture_edges "$D/postflight" &&
plan_gpt --observed "$D/postflight" --expect 1111 &&
cmp "$D/installed-gpt/first.bin" "$D/postflight/first.bin" &&
cmp "$D/installed-gpt/last.bin" "$D/postflight/last.bin" &&
echo 'Matched the three readbacks and both GPT copies'
~~~

Windows 부팅 후에는 정상적인 디스크 쓰기로 해시가 달라질 수 있습니다. 이 확인을 먼저 끝내고 [첫 부팅과 드라이버 확인](../DEPLOYMENT.md)으로 이동합니다.

<a id="rollback"></a>
## G. 중단 판정과 GPT 원복 · Failure and rollback

USB 분리·시간 초과는 원격 쓰기가 끝났다는 뜻이 아닙니다. 자동으로 재시도하거나 재부팅하지 마세요. 기록 프로세스가 끝나고 임시 파일 점유가 풀렸음을 확인한 뒤, A의 검사와 독립 보관된 원본 해시 대조부터 반복합니다. 다음은 **읽기 전용** 재분류입니다.

~~~bash
(cd "$D/stock" && sha256sum -c SHA256SUMS) &&
(cd "$D/plan" && sha256sum -c SHA256SUMS) &&
capture_edges "$D/incident-01" &&
plan_gpt --observed "$D/incident-01"
~~~

`--expect` 없이 실행하면 두 끝 상태는 종료 코드 0, 알려진 중간 상태는 3입니다. 코드 1 또는 기타 오류는 작업 중단입니다. 임의 상태, 찢어진 섹터, 예상 밖 변경은 추측으로 복구하지 않습니다. 원본이 없거나 작업 종결을 확인할 수 없다면 표를 사용하지 마세요.

**원복 결정 후에만** `plan/original/`의 해당 한 섹터를 D와 같은 LBA에 사용합니다. 아래는 전체 순서를 한눈에 보는 표입니다. 실제로는 매번 **첫 글자 한 개만** 처리한 뒤 새 양쪽 덤프로 다음 상태를 확인합니다. 비트는 유효성 표시가 아니라 저장된 섹터와의 바이트 일치 표시입니다.

| 현재 BHPM | 원본 파일 순서 | 한 섹터 뒤 반드시 확인할 상태 |
| --- | --- | --- |
| `0000` | GPT 기록 없음 | 원본으로 유지 |
| `1000` | B | `0000` |
| `1100` | B H | `0100` |
| `1110` | P B H | `1100` |
| `1111` | B H P M | `0111` |
| `0100` | H | `0000` |
| `0111` | H P M | `0011` |
| `0011` | P M | `0001` |
| `0001` | M | `0000` |

~~~bash
capture_edges "$D/restored" &&
plan_gpt --observed "$D/restored" --expect 0000 &&
cmp "$D/stock/first.bin" "$D/restored/first.bin" &&
cmp "$D/stock/last.bin" "$D/restored/last.bin" &&
echo 'Original GPT bytes verified'
~~~

**이 결과로 복원된 것은 GPT뿐입니다.** [순정 Android 복구](README.ko.md#restore) 또는 [English recovery](README.md#restore)를 따릅니다. `0000` does not restore Android, undo a Windows transfer, recover encryption keys or reset Knox. Never boot a mixed set.
