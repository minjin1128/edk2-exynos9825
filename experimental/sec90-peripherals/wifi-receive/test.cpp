// SPDX-License-Identifier: MIT
// Synthetic, single-threaded exerciser for the project receive policy.
// No packet captures, hardware callbacks or network connections.
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include "RxFilter.h"

using UCHAR = unsigned char;
using USHORT = unsigned short;
using ULONGLONG = unsigned long long;
using NETADAPTER = void *;
using BOOLEAN = bool;
using KIRQL = int;
using KSPIN_LOCK = bool;
#define TRUE true
#define _Use_decl_annotations_
#define RtlCopyMemory std::memcpy
#define RtlEqualMemory(a, b, n) (std::memcmp(a, b, n) == 0)

#include "FilterState.inc"
struct WIN_DEV {
    NETADAPTER Adapter{};
    KSPIN_LOCK Lock{};
    CX_NET_RECEIVE NetRx{};
    BOOLEAN WdiMaskSeen{}, WdiListSeen{};
    CX_RX_FILTER Filter{};
    ULONGLONG Run{};
};
using WDFDEVICE = WIN_DEV *;
static WIN_DEV *WinDev(WDFDEVICE dev) { return dev; }
static void KeAcquireSpinLock(KSPIN_LOCK *lock, KIRQL *saved) {
    assert(!*lock);
    *lock = true;
    *saved = 0;
}
static void KeReleaseSpinLock(KSPIN_LOCK *lock, KIRQL saved) {
    assert(*lock && saved == 0);
    *lock = false;
}

#include "Callback.inc"
#include "NetFilter.inc"
#include "Effective.inc"

// Use deliberately synthetic group sentinels. This fixture only exercises
// directed Ethernet frames and tests the multicast list at the policy layer.
extern "C" unsigned CxFilterResult(const CX_RX_FILTER *p, const CX_U8 station[6],
                                     const CX_U8 peer[6], int secure, int authorized,
                                     int pairwise, const CX_U8 *eth, CX_U16 bytes) {
    const CX_U8 pae[6]{}, all[6]{};
    unsigned i;
    #include "Admit.inc"
}

static void bind(WIN_DEV &device, ULONGLONG generation) {
    KIRQL saved;
    KeAcquireSpinLock(&device.Lock, &saved);
    NetRxBindLocked(&device, generation);
    KeReleaseSpinLock(&device.Lock, saved);
}

int main() {
    WIN_DEV d{};
    int instance, stale;
    ctx.Device = &d;
    d.Adapter = &instance;
    d.Run = 1;
    bind(d, d.Run);
    RegisterNetRx(d.Adapter);
    assert(live);
    CX_RX_FILTER effective{};
    d.Filter.EapolWithoutKey = 1;
    auto policy = [&]() {
        EffectiveFilter(&d, &effective);
        assert(!d.Lock && effective.EapolWithoutKey == 1);
        return effective.PacketMask;
    };
    UCHAR frame[18]{}, station[6]{}, peer[6]{};
    for (unsigned i = 0; i < 6; ++i) {
        station[i] = frame[i] = static_cast<UCHAR>(2 * (i + 1));
        peer[i] = frame[i + 6] = static_cast<UCHAR>(2 * (i + 7));
    }
    frame[12] = 0x88;
    frame[13] = 0x8e;
    auto admit = [&](int pairwise) {
        policy();
        return CxFilterResult(&effective, station, peer, 1, 0, pairwise, frame, sizeof(frame));
    };
    // Before the directed callback there is no permission. A stale callback
    // must not alter the result. Only the matching adapter may update it.
    MockFilter directed{CxFilterDirected};
    assert(admit(0) == GateDirectedOff);
    live(&stale, &directed);
    assert(admit(0) == GateDirectedOff);
    live(d.Adapter, &directed);
    assert(admit(0) == GateAccepted);
    assert(admit(1) == GatePrivacyDenied);
    frame[6] ^= 2;
    assert(admit(0) == GateSource);
    frame[6] ^= 2;
    frame[17] = 1;
    assert(admit(0) == GateBody);
    frame[17] = 0;
    frame[13] = 0;
    assert(admit(0) == GateNotEapol);
    frame[13] = 0x8e;
    d.WdiMaskSeen = true;
    assert(admit(0) == GateDirectedOff);
    unsigned cases = 0;
    for (unsigned net = 0; net <= CxFilterMask; ++net) {
        MockFilter filter{net};
        live(d.Adapter, &filter);
        for (unsigned wdi = 0; wdi <= CxFilterMask; ++wdi) {
            d.Filter.PacketMask = wdi;
            assert(policy() == (net & wdi));
            ++cases;
        }
    }
    NET_ADAPTER_LINK_LAYER_ADDRESS entry{};
    entry.Length = 6;
    entry.Address[0] = 1;
    MockFilter groups{CxFilterMulticast, 1, &entry};
    live(d.Adapter, &groups);
    d.WdiListSeen = true;
    assert(policy() == CxFilterMulticast && !effective.Count);
    d.Filter.Count = 1;
    std::memcpy(d.Filter.Multicast[0], entry.Address, 6);
    assert(policy() == CxFilterMulticast && effective.Count == 1);
    entry.Length = 5;
    live(d.Adapter, &groups);
    assert(!policy() && gN976nRxNet.Invalid == 1);
    live(d.Adapter, &directed);
    assert(policy() == CxFilterDirected);
    ++d.Run;
    assert(!policy());
    bind(d, 0);
    live(d.Adapter, &directed);
    assert(!policy() && gN976nRxNet.Stale == 2);
    assert(cases == 256);
    std::puts("PASS 256 mask pairs, directed receive, privacy, multicast, invalid and stale callbacks");
}
