/* Debugger-only per-load evidence. No request buffers, pointers or MMIO values
 * are published. Only coordinate rows take this private, leaf spin lock;
 * no WDF, I/O or completion takes place while it is held. */
#pragma once
#define TAP_FLOW_CAPACITY 64
#define TAP_FLOW_MAGIC 0x31504154u
enum TAP_FLOW_COUNTER {
    TapAccepted, TapReady, TapOneBegin, TapOneOk, TapTailBegin, TapTailOk,
    TapValidated, TapQueueOk, TapHidOk, TapHidFail, TapCounterCount
};
enum TAP_FLOW_STAGE {
    TapDecoded=1, TapEnqueued=2, TapCompleted=4, TapReportMatched=8, TapCompletionError=16
};
typedef struct {
    ULONGLONG Id, IsrTicket, Message, PacketIndex, BatchCount;
    ULONGLONG Contact, Action, X, Y, Stages;
    ULONGLONG LastHidStatus, ReportCount, OneStartQpc, OneDoneQpc;
    ULONGLONG TailStartQpc, TailDoneQpc, QueueQpc, HidDoneQpc;
} TAP_FLOW_CONTACT;
typedef struct {
    LONG64 Magic, Version, Capacity, Bytes, LoadQpc, LoadTime;
    volatile LONG64 Revision, NextContact, Counts[TapCounterCount];
    volatile LONG64 LastOneStatus, LastTailStatus;
    TAP_FLOW_CONTACT FirstPress;
    TAP_FLOW_CONTACT Rows[TAP_FLOW_CAPACITY];
} TAP_FLOW_STATE;
C_ASSERT(sizeof(TAP_FLOW_CONTACT)==144);
C_ASSERT(sizeof(TAP_FLOW_STATE)==9520);
DECLSPEC_ALIGN(8) TAP_FLOW_STATE TapFlow = {TAP_FLOW_MAGIC,1,TAP_FLOW_CAPACITY,sizeof(TAP_FLOW_STATE)};
static KSPIN_LOCK TapFlowLock;

static VOID TapInit(VOID)
{
    LARGE_INTEGER time;
    KeInitializeSpinLock(&TapFlowLock);
    KeQuerySystemTimePrecise(&time);
    TapFlow.LoadTime=time.QuadPart;
    TapFlow.LoadQpc=KeQueryPerformanceCounter(NULL).QuadPart;
}

static ULONGLONG TapNow(VOID)
{
    return (ULONGLONG)KeQueryPerformanceCounter(NULL).QuadPart;
}

static VOID TapCount(enum TAP_FLOW_COUNTER counter)
{
    InterlockedIncrement64(&TapFlow.Counts[counter]);
}

static ULONGLONG TapNewContact(TAP_FLOW_CONTACT *row)
{
    KIRQL irql;
    ULONGLONG id;
    KeAcquireSpinLock(&TapFlowLock,&irql);
    InterlockedIncrement64(&TapFlow.Revision);
    id=(ULONGLONG)++TapFlow.NextContact;
    row->Id=id;
    row->Stages=TapDecoded;
    TapFlow.Rows[(id-1)%TAP_FLOW_CAPACITY]=*row;
    if(row->Action==N976nY771Press && !TapFlow.FirstPress.Id)
        TapFlow.FirstPress=*row;
    InterlockedIncrement64(&TapFlow.Revision);
    KeReleaseSpinLock(&TapFlowLock,irql);
    return id;
}

/* A move can replace a queued move. The old contact row stays merely
 * enqueued. Recovery and timer-generated reports always carry id zero. */
static VOID TapReportStage(ULONGLONG id,BOOLEAN completion,NTSTATUS status,
                           const inputReport54_t *report)
{
    if(!id)return;
    if(completion)TapCount(NT_SUCCESS(status)?TapHidOk:TapHidFail);
    else TapCount(TapQueueOk);
    ULONGLONG now=TapNow();
    KIRQL irql;
    KeAcquireSpinLock(&TapFlowLock,&irql);
    InterlockedIncrement64(&TapFlow.Revision);
    TAP_FLOW_CONTACT *targets[2]={&TapFlow.Rows[(id-1)%TAP_FLOW_CAPACITY],&TapFlow.FirstPress};
    for(ULONG i=0;i<2;++i){
        TAP_FLOW_CONTACT *row=targets[i];
        if(row->Id!=id)continue;
        if(!completion){
            row->Stages|=TapEnqueued;
            row->QueueQpc=now;
            continue;
        }
        row->LastHidStatus=(ULONG)status;
        row->ReportCount=report->DIG_TouchScreenContactCount;
        if(!NT_SUCCESS(status)){
            row->Stages|=TapCompletionError;
            continue;
        }
        row->HidDoneQpc=now;
        row->Stages|=TapCompleted;
        for(ULONG j=0;j<row->ReportCount && j<S6SY761_MAX_CONTACTS;++j){
            ULONG offset=j*(ULONG)sizeof(inputpoint);
            ULONG x=report->points[offset+2]|((ULONG)report->points[offset+3]<<8);
            ULONG y=report->points[offset+4]|((ULONG)report->points[offset+5]<<8);
            /* Lift reports deliberately retain the last committed tip coordinates. */
            if(report->points[offset+1]==row->Contact &&
               report->points[offset]==(UCHAR)(row->Action!=N976nY771Release) &&
               (row->Action==N976nY771Release || (x==row->X && y==row->Y))){
                row->Stages|=TapReportMatched;
                break;
            }
        }
    }
    InterlockedIncrement64(&TapFlow.Revision);
    KeReleaseSpinLock(&TapFlowLock,irql);
}
