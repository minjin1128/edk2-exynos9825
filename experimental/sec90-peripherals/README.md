# Reproducing Wi-Fi receive and table checks

The first host case reproduces how a directed handshake message could reach Windows after the adapter supplied the receive filter. The second exercises a performance change proposed after the data port opened.

One Windows 11 23H2 capture on the SM-N976N showed 2,102 checks of the private Wi-Fi translation tables in 13.106 seconds. The checks took 12.411 seconds of elapsed time, including preemption. FIX25 (0.90.4.26) changed how the driver reads these tables. The [platform report](../../docs/PLATFORM.md) separates the earlier phone measurement from the candidate tested here.

## Run on a host

From the repository root, use Python 3.9 or later and Clang with C11 and C++17 support on a 64-bit POSIX host with pthreads and `aligned_alloc`. The second command additionally needs the AddressSanitizer and UndefinedBehaviorSanitizer runtimes.

```sh
python3 experimental/sec90-peripherals/check.py
python3 experimental/sec90-peripherals/check.py --sanitize
```

[check.py](check.py) verifies the source and measurement hashes in the [manifest](manifest.json), recalculates the FIX24 timing and UFS medians from [selected aggregates](measurements.json), compiles in a temporary directory, runs both tests with assertions enabled and compares their output. The first command runs an optimized build. The second repeats it and runs an instrumented build. Each mode prints `PASS 256 mask pairs` and `PASS 95 calls` followed by the case summaries. A mismatch, timeout, assertion or sanitizer failure returns a nonzero exit status. The test needs no device, network connection, firmware, Windows SDK or private build tree.

## How receive filtering changed

In the .4.18 trace, Windows had supplied no WDI packet-filter command by the time the driver checked the directed receive permission. A valid adapter filter could therefore go unused. FIX18 (.4.19) also consumed the NetAdapterCx callback. The distinction between **no WDI mask yet** and **an explicit zero mask** mattered.

| Step | Source and required state |
| --- | --- |
| Start | [FilterState.inc](wifi-receive/FilterState.inc) stores the current run and a private policy copy. [NetFilter.inc](wifi-receive/NetFilter.inc) binds the run under the adapter lock and registers the callback before adapter start. |
| Observe | The callback validates lengths and list bounds, copies the policy while locked and rejects stale adapter callbacks. An invalid list clears permissions. |
| Combine | [Effective.inc](wifi-receive/Effective.inc) takes a snapshot under the lock. A serial worker applies the adapter mask, intersecting it with the WDI mask if supplied. WDI retains control over privacy exemptions. |
| Decide | [Admit.inc](wifi-receive/Admit.inc) returns a specific disposition from [RxFilter.h](wifi-receive/RxFilter.h). Only `GateAccepted` permits this stage to pass. The caller still owns run, association, retirement, port and queue checks. |

The [public harness](wifi-receive/test.cpp) uses [mock callbacks](wifi-receive/Callback.inc) and synthetic inputs. It reproduces a directed denial, delivers the missing policy, tests privacy and length checks, compares all 16 × 16 mask pairs and exercises stale calls and list intersection. Its group sentinels are placeholders. The test covers directed frames and multicast list policy only. It does not replay a handshake, disclose packet data or emulate concurrent Windows callbacks.

### Dependencies beyond the fixture

The actual station used the ARM64 WDK, WDF, NetAdapterCx, WiFiCx and a WDI command worker. The worker depended on an active radio generation, PCIe ownership, guarded receive and transmit rings, interrupts, trusted firmware input and a current association. Moving from 96 to 511 receive postings in .4.17 required expanding the private translation plan to five leaf pages. Later fixes included statistics replies, device lifetime handling and worker timing. Rebuilding a working phone adapter requires that complete chain. This directory provides independently runnable components.

## How table verification changed

1. [PrivateTable.h](wifi-table/PrivateTable.h) defines the memory layout. A 256 KiB root and five 4 KiB leaf pages total 282,624 bytes. [Msg1.h](wifi-table/Msg1.h) supplies the fixed-width types.
2. [PrivateTable.c](wifi-table/PrivateTable.c) rejects overlap and aliases, constructs a synthetic table and verifies every word, including gaps and unused entries.
3. [issued.inc](wifi-table/issued.inc) contains the FIX25 readback routine. An aligned scratch slot holds a fresh copy on each call. A concurrent caller gets a separate allocation. The full read now uses 35,328 eight-byte samples in place of 70,656 four-byte samples.
4. [table.c](wifi-table/table.c) supplies synthetic memory, time and operating-system callbacks. It checks consecutive reads, mutations at 11 root and 40 leaf positions, alias rejection, allocation failure, alignment, clock reversal and two deliberately overlapping callers with opposite validation outcomes.

The test models RAM and driver state. It cannot measure device bus traffic, reproduce Windows scheduling or establish a throughput improvement. The driver assumes a trusted allocation and an already validated memory range. The fixture supplies those preconditions. No hardware is configured.

## Source identity

The five table sources carry MIT identifiers. Those files, the public test harness and the runner use the [project license](../../LICENSE). The receive selection preserves the [WIN1 reference license](wifi-receive/LICENSE-9820.txt). The station project consulted the [pinned Exynos9820WlanCx reference](https://github.com/ilyatbn/exynos-woa/tree/b5696c14cd75d4e748c9d0b64516613f9f124766/drivers/Exynos9820WlanCx) for capability, association and allocation conventions.

The receive header matches the staged .4.19, .4.25 and .4.26 hashes. The admission fragment reproduced the matching C function within the original translation unit for those same builds. The adapter fragments and mock callbacks are the original .4.19 sources. The new public harness supplies their surrounding types and calls.

The three MSG1 files match the staged FIX25 driver input hashes, including the expanded five-page definition and duplicate-page check. The include file reproduces the FIX25 fragment historically staged under `issued.inc` for the host test. Its hash and the test hash match the original host verification record. The public runner checks those inputs directly.
