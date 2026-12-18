// SPDX-License-Identifier: MIT
// Called on the single port worker before SET_SSID and after confirmed association.
// Only dereference cached addresses validated by Ring1Discover for this lease.
// A pointer newly reported by the chip is a comparison value, never a read target.
static enum WIN_RING_TABLE_STATE WinRingTableState(CTRL_TRANSPORT *t)
{
    const struct RING1_LAYOUT *layout = &t->Layout;
    ULONG shared, info, table;
    if (!Chip32(t, RAM_END - 4, &shared)) return WinRingUnavailable;
    if (shared != layout->Shared) return WinRingTableChanged;
    if (layout->Shared > RAM_END - 0x34 ||
        !Chip32(t, layout->Shared + 0x30, &info)) return WinRingUnavailable;
    if (info != layout->RingInfo) return WinRingTableChanged;
    if (!Chip32(t, layout->RingInfo, &table)) return WinRingUnavailable;
    return table == layout->Ring[0].Descriptor ? WinRingSameTable : WinRingTableChanged;
}

static int WinRingReadSpec(CTRL_TRANSPORT *t, unsigned id, WIN_RING_SPEC *spec)
{
    const struct RING1_COMMON_RING *ring = &t->Layout.Ring[id];
    ULONG desc = ring->Descriptor;
    if (desc < RAM_BOTTOM || desc > RAM_END - 16 || (desc & 3u) ||
        desc - 16u * id != t->Layout.Ring[0].Descriptor) return 0;

    // KOR12 ABI7 ring_mem packs the two little-endian 16-bit fields at +4/+6.
    ULONG geometry, lo, hi;
    if (!Chip32(t, desc + 4, &geometry) || !Chip32(t, desc + 8, &lo) ||
        !Chip32(t, desc + 12, &hi)) return 0;
    spec->ExpectedLo = t->R.Domain->Plan.Control.RingIova[id];
    spec->ExpectedHi = 0; // PublishRings installs private low-address IOVAs.
    spec->ExpectedDepth = ring->Depth;
    spec->ExpectedItemBytes = ring->ItemBytes;
    spec->ActualLo = lo;
    spec->ActualHi = hi;
    spec->ActualDepth = geometry & 0xffffu;
    spec->ActualItemBytes = geometry >> 16;
    return 1;
}

static void WinRingObserve(WIN_OWNER *o, WIN_LIVE *x, RADIO_U64 run, RADIO_U64 assoc,
                           enum RX_TRACE_POINT point, RADIO_U32 millis)
{
    WIN_RING_DIAG *record = &x->RingDiag;
    if (point != RxTraceBegin && point != RxTraceAssociation) return;
    if (point == RxTraceBegin) {
        RtlZeroMemory(record, sizeof(*record));
        record->Run = run;
        record->Assoc = assoc;
    }
    if (record->Run != run || record->Assoc != assoc) return;
    WIN_RING_SAMPLE *sample = point == RxTraceBegin ? &record->Before : &record->After;
    if (sample->Present) return;
    sample->Present = 1;
    sample->Millis = millis;
    RADIO_SESSION *s = &x->Rx.Session;
    if (ReadAcquire(&o->Closing) || !x->Rx.Configured || !RadioRingOwns(s,run)) return;
    CTRL_TRANSPORT *t = s->Transport;
    sample->TableState = WinRingTableState(t);
    if (sample->TableState != WinRingSameTable) return;

    unsigned valid = 0;
    if (WinRingReadSpec(t,1,&sample->Rings[0])) valid |= 1u;
    if (WinRingReadSpec(t,4,&sample->Rings[1])) valid |= 2u;

    // A removal, generation change or table movement during the sample makes
    // its contents unusable. Consumers must consult ValidMask before comparing.
    if (ReadAcquire(&o->Closing) || !RadioRingOwns(s,run)) {
        sample->TableState = WinRingUnavailable;
        return;
    }
    sample->TableState = WinRingTableState(t);
    if (sample->TableState == WinRingSameTable) sample->ValidMask = valid;
}
