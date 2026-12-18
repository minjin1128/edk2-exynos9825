// One N976N station per device. Publish counts, never addresses or frame bytes.
// All NetRx and diagnostic writes are under the existing adapter lock.
struct RX_NET_DIAGNOSTIC {
    unsigned Sequence, Format, Registered, Calls, Applied, Invalid, Stale, Zeros;
    unsigned LastRaw, LastData, OtherBits, LastCount, Closed, Bound, Seen, LastInvalid;
};
extern "C" {
volatile RX_NET_DIAGNOSTIC gN976nRxNet;
}

static void NetRxBegin()
{
    ++gN976nRxNet.Sequence;
    gN976nRxNet.Format=0x4190001u;
}

static void NetRxBindLocked(WIN_DEV *d, ULONGLONG run)
{
    NetRxBegin();
    d->NetRx={};
    d->NetRx.Run=run;
    if (run) ++gN976nRxNet.Registered;
    else ++gN976nRxNet.Closed;
    gN976nRxNet.Bound=run!=0;
    gN976nRxNet.Seen=0;
    ++gN976nRxNet.Sequence;
}

static EVT_NET_ADAPTER_SET_RECEIVE_FILTER SetNetRx;
_Use_decl_annotations_
static void NTAPI SetNetRx(NETADAPTER adapter, NETRECEIVEFILTER filter)
{
    auto d=WinDev(AdapterLink(adapter)->Device);
    const unsigned raw=static_cast<unsigned>(NetReceiveFilterGetPacketFilter(filter));
    const SIZE_T count=NetReceiveFilterGetMulticastAddressCount(filter);
    const auto list=count && count<=CxMaxMulticast ? NetReceiveFilterGetMulticastAddressList(filter) : nullptr;
    CX_RX_FILTER next{};
    // Native 802.11 can carry non-data flags. None grant a data permission.
    unsigned invalid=count>CxMaxMulticast?1u:(count && !list?2u:0u);
    for (SIZE_T i=0; !invalid && i<count; ++i) {
        if (list[i].Length!=6 || !(list[i].Address[0]&1)) invalid=3;
        else RtlCopyMemory(next.Multicast[i],list[i].Address,6);
    }
    if (!invalid) {
        next.Count=static_cast<unsigned>(count);
        next.PacketMask=raw & CxFilterMask;
    } else {
        // This callback cannot return failure. Never leave an older allow in force.
        next={};
    }

    KIRQL irql;
    KeAcquireSpinLock(&d->Lock,&irql);
    NetRxBegin();
    ++gN976nRxNet.Calls;
    if (d->Adapter!=adapter || !d->NetRx.Run) {
        ++gN976nRxNet.Stale;
    } else {
        d->NetRx.Policy=next;
        d->NetRx.Seen=TRUE;
        gN976nRxNet.Seen=1;
        if (invalid) ++gN976nRxNet.Invalid;
        else ++gN976nRxNet.Applied;
        if (!raw) ++gN976nRxNet.Zeros;
        gN976nRxNet.LastRaw=raw;
        gN976nRxNet.LastData=next.PacketMask;
        gN976nRxNet.OtherBits|=raw & ~static_cast<unsigned>(CxFilterMask);
        gN976nRxNet.LastCount=count>CxMaxMulticast?~0u:static_cast<unsigned>(count);
        gN976nRxNet.LastInvalid=invalid;
    }
    ++gN976nRxNet.Sequence;
    KeReleaseSpinLock(&d->Lock,irql);
}

static void RegisterNetRx(NETADAPTER adapter)
{
    constexpr unsigned supported=static_cast<unsigned>(NetPacketFilterFlagDirected) | static_cast<unsigned>(NetPacketFilterFlagMulticast) |
                                 static_cast<unsigned>(NetPacketFilterFlagAllMulticast) | static_cast<unsigned>(NetPacketFilterFlagBroadcast);
    static_assert(supported==CxFilterMask && NetPacketFilterFlagDirected==1 &&
                  NetPacketFilterFlagMulticast==2 && NetPacketFilterFlagAllMulticast==4 &&
                  NetPacketFilterFlagBroadcast==8, "NetAdapterCx data filter ABI");
    NET_ADAPTER_RECEIVE_FILTER_CAPABILITIES caps;
    NET_ADAPTER_RECEIVE_FILTER_CAPABILITIES_INIT(&caps,SetNetRx);
    caps.SupportedPacketFilters=static_cast<NET_PACKET_FILTER_FLAGS>(supported);
    caps.MaximumMulticastAddresses=CxMaxMulticast;
    NetAdapterSetReceiveFilterCapabilities(adapter,&caps);
}
