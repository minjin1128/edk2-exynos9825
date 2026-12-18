// Called by the serial RX worker. No NetCx pointers survive the callback.
// The lock protects only the snapshot. Compare and deliver outside it.
static void EffectiveFilter(WIN_DEV *d, CX_RX_FILTER *out)
{
    CX_NET_RECEIVE net;
    KIRQL irql;
    KeAcquireSpinLock(&d->Lock,&irql);
    net=d->NetRx;
    KeReleaseSpinLock(&d->Lock,irql);
    *out=d->Filter;
    if (!net.Run || net.Run!=d->Run) { out->PacketMask=0; return; }
    if (!net.Seen) return; // Original WDI policy, initially zero.
    const auto &p=net.Policy;
    out->PacketMask=d->WdiMaskSeen ? p.PacketMask & d->Filter.PacketMask : p.PacketMask;
    out->Count=0;
    if (!(out->PacketMask & CxFilterMulticast) || (out->PacketMask & CxFilterAllMulticast)) return;
    // If both lists were supplied, never extend either list.
    for (unsigned i=0;i<p.Count;++i) {
        bool ok=!d->WdiListSeen;
        for (unsigned j=0;!ok && j<d->Filter.Count;++j)
            ok=RtlEqualMemory(p.Multicast[i],d->Filter.Multicast[j],6)!=0;
        if (ok) {
            RtlCopyMemory(out->Multicast[out->Count],p.Multicast[i],6);
            ++out->Count;
        }
    }
}
