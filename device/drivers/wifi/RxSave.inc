// SPDX-License-Identifier: MIT
// The station worker owns the attempt and its saved end snapshot. Registry writes
// are best effort and do not affect Windows association or the power transition.
#include "FwCounts.inc"

static void FwReadCounters(WIN_OWNER *o, WIN_LIVE *x, FW_RX_COUNTERS *counts)
{
    static const UCHAR iovar[] = "counters";
    USHORT actual = 0;
    INT32 fw = 0;
    RtlZeroMemory(counts,sizeof(*counts));
    counts->Status = FwUnavailable;
    if (WinCurrent(o->Device,o->Run) != x || x->SecretDirty ||
        !x->Rx.Configured || !RadioRingOwns(&x->Rx.Session,o->Run)) return;
    if (!WinExchangeAt(o->Device,o->Run,262,iovar,sizeof(iovar),
                              x->CounterReply,sizeof(x->CounterReply),&actual,&fw,ObsEndCounts,x->TraceAssoc)) {
        counts->Status = FwTransport;
    } else if (fw != 0) {
        counts->Status = FwRejected;
        counts->FirmwareStatus = fw;
    } else {
        FwParse(x->CounterReply,actual,counts);
    }
    counts->Millis = (unsigned)(NowMs()-x->TraceStart);
}

static void RxWriteSaved(WDFDEVICE device, const RX_SAVED *s)
{
    DECLARE_CONST_UNICODE_STRING(first,L"RxPath416A");
    DECLARE_CONST_UNICODE_STRING(second,L"RxPath416B");
    WDFKEY key;
    if (NT_SUCCESS(WdfDeviceOpenRegistryKey(device,PLUGPLAY_REGKEY_DEVICE,
                   KEY_SET_VALUE,WDF_NO_OBJECT_ATTRIBUTES,&key))) {
        (void)WdfRegistryAssignValue(key,(s->Trace.Attempt&1)?&first:&second,REG_BINARY,sizeof(*s),(PVOID)s);
        WdfRegistryClose(key);
    }
}

static void RxSave(WIN_OWNER *o, WIN_LIVE *x, unsigned point)
{
    if (!x || !x->Trace || x->TraceAttempt!=x->Trace->Attempt || (x->Trace->Sequence&1)) return;
    RX_SAVED s={0};
    s.Magic=RxSavedMagic;
    s.Version=RxSavedVersion;
    s.Size=sizeof(s);
    s.SavePoint=point;
    LARGE_INTEGER utc;
    KeQuerySystemTimePrecise(&utc);
    s.Utc100ns=(ULONGLONG)utc.QuadPart;
    s.Uptime100ns=KeQueryInterruptTime();
    s.Trace=*x->Trace;
    s.IncompleteHeaders=x->Rx.IncompleteHeaders-x->TraceHeaderBase;
    RxPathRead(o->Run,x->TraceAssoc,&s.Path);
    x->SavedFacts=s.Path.Facts;
    s.JoinValid=WinJoinProgressRead(o->Device,o->Run,x->TraceAssoc,&s.Join) ? 1u : 0u;
    s.JoinStartUtc100ns=x->JoinStartUtc;
    RtlCopyMemory(s.StationMac,o->Mac,sizeof(s.StationMac));
    if (s.JoinValid) RtlCopyMemory(s.TargetBssid,s.Join.TargetBssid,sizeof(s.TargetBssid));
    s.Before=x->BeforeCounters;
    if (x->RingDiag.Run == o->Run && x->RingDiag.Assoc == x->TraceAssoc)
        s.RingDiag = x->RingDiag;
    if (x->Evidence.Run == o->Run && x->Evidence.Assoc == x->TraceAssoc)
        s.Evidence=x->Evidence;
    s.PostedTarget=x->Rx.Pool.DataTarget;
    s.BatchTarget=x->Rx.Pool.InitialBatch.Target;
    s.BatchStaged=x->Rx.Pool.InitialBatch.Staged;
    s.BatchProducerAttempts=x->Rx.Pool.InitialBatch.ProducerAttempts;
    s.BatchDoorbellAttempts=x->Rx.Pool.InitialBatch.DoorbellAttempts;
    s.BatchCommitted=x->Rx.Pool.InitialBatch.Committed;
    s.PostedBytes=x->Rx.Pool.Data[0].PostedBytes;
    s.RxOffset=x->Rx.Pool.RxOffset;
    s.FwRxBudget=x->Rx.AdvertisedRxBudget;
    if (point==RxSavedEnd) {
        // Preserve the complete end record even if removal races the after query.
        s.After.Status=FwUnavailable;
        x->CounterEnd=s;
        x->CounterEndPending=TRUE;
    }
    RxWriteSaved(o->Device,&s);
}

static void FwFinishCounters(WIN_OWNER *o, WIN_LIVE *x)
{
    if (!x->CounterEndPending) return;
    x->CounterEndPending=FALSE;
    RX_SAVED *s=&x->CounterEnd;
    ULONGLONG run=((ULONGLONG)s->Trace.RunHigh<<32)|s->Trace.RunLow;
    ULONGLONG assoc=((ULONGLONG)s->Trace.AssocHigh<<32)|s->Trace.AssocLow;
    if (!s->Trace.Finished || !x->Trace || x->Trace->Attempt!=s->Trace.Attempt ||
        o->Run!=run || assoc!=x->TraceAssoc) return;
    // Called after callbacks have returned and before dispatching any new work.
    // The normal bounded transport may drain other ring slots into its CPU queue;
    // it never calls the station's on-frame/on-tick/on-request handlers inline.
    FwReadCounters(o,x,&s->After);
    RxWriteSaved(o->Device,s);
}
