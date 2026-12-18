// SPDX-License-Identifier: MIT
// Invoked synchronously from the PASSIVE_LEVEL D0 entry. No data path, IOCTL
// interface or interrupt source is exposed by this development driver.
#define CHIP_RAM_BASE 0x170000u
#define CHIP_RAM_END  0x300000u
extern const unsigned char FwSta[1297036], FwVars[9892];

typedef struct {
    ULONG Signature, Version, Bytes, Token, ModuleVid, OpenStatus, CloseStatus, BootStatus;
    struct FW_RECEIPT Firmware;
} FW_BOOT_REPORT;
volatile FW_BOOT_REPORT gN976nFwBoot;
volatile struct RING1_LAYOUT gN976nRingLayout;
volatile NTSTATUS gN976nOfflineDomainStatus;
C_ASSERT(sizeof(FW_BOOT_REPORT)==21*sizeof(ULONG));

/* Read-only telemetry. FirstFailure survives a successful aperture close. */
typedef struct {
    ULONG Token, Method, FirstFailure, LastAddress, CheckedBlocks, ElapsedMs, TailWord;
} FW_BOOT_PROGRESS;
volatile FW_BOOT_PROGRESS gN976nFwProgress;

static NTSTATUS Remember(NTSTATUS status)
{
    if (!NT_SUCCESS(status) && !gN976nFwProgress.FirstFailure)
        gN976nFwProgress.FirstFailure=(ULONG)status;
    return status;
}
static NTSTATUS BootMethod(WDFDEVICE device, PORT_METHOD method)
{
    PORT_DEVICE *ctx=PortContext(device);
    ULONG reply=0;
    NTSTATUS s;
    gN976nFwProgress.Method=(ULONG)method;
    if (!ctx->Lease.Active || ctx->Lease.Quarantined || !ctx->Lease.Cookie ||
        InterlockedCompareExchange(&ctx->SurpriseRemoved,0,0)) return Remember(STATUS_DEVICE_NOT_READY);
    s=Evaluate(device,method,ctx->Lease.Cookie,&reply);
    if (!NT_SUCCESS(s)) return Remember(s);
    return Remember(reply==ctx->Lease.Cookie ? STATUS_SUCCESS : STATUS_DEVICE_PROTOCOL_ERROR);
}

static unsigned long long BootNow(void *unused)
{
    ULONGLONG qpc;
    UNREFERENCED_PARAMETER(unused);
    return KeQueryInterruptTimePrecise(&qpc)/10000u;
}
static int BootCheck(void *device, uint32_t token, int halted)
{
    PORT_DEVICE *ctx=PortContext(device);
    ULONGLONG elapsed=BootNow(NULL)-ctx->BeginMs;
    gN976nFwProgress.ElapsedMs=(ULONG)elapsed;
    if (elapsed>60000) { Remember(STATUS_IO_TIMEOUT); return 0; }
    if (!ctx->Prepared || !ctx->Tcm || ctx->Lease.Cookie!=token || (halted && !ctx->Halted)) {
        Remember(STATUS_INVALID_DEVICE_STATE); return 0;
    }
    return NT_SUCCESS(BootMethod(device,PortFwCheck));
}
static int BootHalt(void *device)
{
    if (!NT_SUCCESS(BootMethod(device,PortFwHalt))) return 0;
    PortContext(device)->Halted=TRUE;
    return 1;
}
static int BootStart(void *device)
{
    if (!PortContext(device)->Halted || !NT_SUCCESS(BootMethod(device,PortFwStart))) return 0;
    PortContext(device)->Halted=FALSE;
    return 1;
}
static int AddressOk(uint32_t a,uint32_t n)
{
    return n && !((a|n)&3u) &&
        ((a==0 && n==4) || (a>=CHIP_RAM_BASE && a<CHIP_RAM_END && n<=CHIP_RAM_END-a));
}
static int BootWrite(void *device,uint32_t a,const uint8_t *src,uint32_t n)
{
    PORT_DEVICE *ctx=PortContext(device);
    ULONG i,word;
    if (!ctx->Halted || !ctx->Tcm || !src || n>2048 || !AddressOk(a,n) ||
        InterlockedCompareExchange(&ctx->SurpriseRemoved,0,0)) return 0;
    gN976nFwProgress.LastAddress=a;
    for (i=0;i<n;i+=4) {
        if (ctx->SurpriseRemoved) { Remember(STATUS_DEVICE_REMOVED); return 0; }
        RtlCopyMemory(&word,src+i,4);
        WRITE_REGISTER_ULONG((PULONG)(ctx->Tcm+a+i),word);
    }
    KeMemoryBarrier();
    if (InterlockedCompareExchange(&ctx->SurpriseRemoved,0,0)) return 0;
    for (i=0;i<n;i+=4) {
        if (ctx->SurpriseRemoved) { Remember(STATUS_DEVICE_REMOVED); return 0; }
        RtlCopyMemory(&word,src+i,4);
        if (READ_REGISTER_ULONG((PULONG)(ctx->Tcm+a+i))!=word) { Remember(STATUS_DATA_ERROR); return 0; }
    }
    gN976nFwProgress.CheckedBlocks++;
    return 1;
}
static int BootRead(void *device,uint32_t a,uint32_t *out)
{
    PORT_DEVICE *ctx=PortContext(device);
    if (!ctx->Tcm || !out || !AddressOk(a,4) || (!a && !ctx->Halted) ||
        InterlockedCompareExchange(&ctx->SurpriseRemoved,0,0)) return 0;
    gN976nFwProgress.LastAddress=a;
    *out=READ_REGISTER_ULONG((PULONG)(ctx->Tcm+a));
    if (a==CHIP_RAM_END-4) gN976nFwProgress.TailWord=*out;
    return 1;
}
static void BootWait(void *unused)
{
    LARGE_INTEGER delay;
    UNREFERENCED_PARAMETER(unused);
    delay.QuadPart=-10000;
    KeDelayExecutionThread(KernelMode,FALSE,&delay);
}
static NTSTATUS BootOnce(WDFDEVICE device)
{
    PORT_DEVICE *ctx=PortContext(device);
    ULONG vid=0;
    UCHAR seed[128]={0};
    struct FW_BOOT_PORT port={device,BootCheck,BootHalt,BootWrite,BootRead,BootStart,BootNow,BootWait};
    struct FW_IMAGE im={CHIP_RAM_BASE,CHIP_RAM_END-CHIP_RAM_BASE,0x400000,
                         FwSta,FwVars,seed,sizeof(FwSta),sizeof(FwVars)};
    FW_BOOT_REPORT r={0};
    NTSTATUS status,closed=STATUS_SUCCESS;
    r.Signature=0x31425746; r.Version=1; r.Bytes=sizeof(r);
    r.Token=ctx->Lease.Cookie;
    r.OpenStatus=r.CloseStatus=r.BootStatus=(ULONG)STATUS_PENDING;
    gN976nFwBoot=r;
    gN976nFwProgress.Token=r.Token;
    ctx->Halted=FALSE;
    ctx->BeginMs=BootNow(NULL);
    status=Evaluate(device,PortModule,0,&vid);
    r.ModuleVid=vid;
    if (NT_SUCCESS(status) && vid!=0x3353) status=STATUS_DEVICE_CONFIGURATION_ERROR;
    if (NT_SUCCESS(status)) status=BCryptGenRandom(NULL,seed,sizeof(seed),BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    if (NT_SUCCESS(status)) {
        status=BootMethod(device,PortFwOpen);
        r.OpenStatus=(ULONG)status;
        if (NT_SUCCESS(status) && !N976nBootFirmware(&port,r.Token,&im,&r.Firmware))
            status=STATUS_DEVICE_HARDWARE_ERROR;
        struct RING1_LAYOUT layout={0};
        if (NT_SUCCESS(status)) Ring1Discover(&port,&im,&r.Firmware,&layout);
        gN976nRingLayout=layout;
        // Fence even a timed out OPEN. Do not retry any upload in the same generation.
        closed=BootMethod(device,PortFwClose);
        r.CloseStatus=(ULONG)closed;
        if (!NT_SUCCESS(closed)) ctx->Lease.Quarantined=TRUE;
        if (layout.Status==Ring1Ready && NT_SUCCESS(closed) && !ctx->SurpriseRemoved)
            gN976nOfflineDomainStatus=Ring1PrepareOffline(&ctx->Offline,&layout);
    }
    r.BootStatus=(ULONG)Remember(status);
    RtlSecureZeroMemory(seed,sizeof(seed));
    gN976nFwBoot=r;
    // A closed diagnostic failure remains inspectable. Uncertain decode is
    // quarantined and must not start an ISR/data path or issue more PIO.
    return closed;
}
