/* SPDX-License-Identifier: MIT. Independent peer and GIC model for the production BSP. */
#include "efi_fixture.inc"
#include <stdarg.h>
#include <sys/wait.h>
#include <unistd.h>

#define DIST 0x10101000U
#define CPU_IF 0x10102000U
#define ARENA_BYTES 0x4000U
#define ALL_ARENAS (6U * ARENA_BYTES)

enum fault {
  GOOD, WRONG_PROFILE, BAD_HOB, WRONG_SELECTOR, BAD_TIMER, BSP_MAPPING, BSP_RAW_ZERO,
  BSP_GIC_MISMATCH, AP_RAW_ZERO, AP_RAW_MULTI, AP_RAW_DUP, AP_BAD_ID, AP_BAD_COOKIE,
  BAD_M4_MT, BAD_M4_IMPLEMENTER, BAD_EL, GUARD_PRE, MAP_PRE, ALLOC_OVERLAP,
  ALLOC_OUTSIDE, BAD_OWNERSHIP, SPLIT_OWNERSHIP, NO_POOL, MAP_GROWS, MAP_STUCK,
  STRIDE_OVERFLOW, MALFORMED_STRIDE, SMC_REJECT, GUARD_POST, MAP_POST, NO_COMMIT,
  STALLED_COUNTER, REVERSED_COUNTER, MISSING_ARM, BAD_ARM, MISSING_DATA, WRONG_CORE,
  WRONG_SENDER, EXTRA_DATA, MISSING_FENCE, WRONG_FENCE, STALE_ACK, LATE_GUARD,
  FROZEN_COUNT, DOUBLE_FENCE, PRIOR_RECORD_CHANGED, PRIOR_ROUND_CHANGED, LATE_SGI1,
  GOOD_PMR, GOOD_CTLR, GOOD_EN0, ARM_DETAIL, MISSING_ENABLE, EOI_SPLIT, BELOW_FENCE,
  ARM_FALSE_PASS, ARM_FALSE_FAIL, ARM_DETAIL_LIE, ARM_BAD_WIDTH, PRIOR_ARM_CHANGED,
  MIXED_MISSING, OVERSIZE_ROUND
};
static enum fault fault;
static unsigned faultArg, mapRetries, outstandingPools, readsTarget, readsCtlr, readsPmr;
static unsigned sends, fences, arms, duplicateHob;
static unsigned targets[7] = {8, 128, 1, 16, 2, 64, 4}; /* Not in LP number order. */
static unsigned senderInterface=3;
static UINT64 entryTicks[7];
static unsigned screenRow,screenCol;
static char screen[25][81];

VOID *EFIAPI GetNextGuidHob(CONST EFI_GUID *guid,CONST VOID *start)
{
    Need(guid==&gN976nAcpiAdmissionGuid && start);
    return duplicateHob ? &Hob : NULL;
}
static EFI_STATUS EFIAPI clear(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *console)
{
    (void)console;
    screenRow=screenCol=0;
    memset(screen,0,sizeof(screen));
    return EFI_SUCCESS;
}
static EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL Console = {.ClearScreen=clear};
static EFI_SYSTEM_TABLE SystemTable = {.ConOut=&Console};
EFI_SYSTEM_TABLE *gST=&SystemTable;
static void putChar(char c)
{
    if (c=='\r') { screenCol=0; return; }
    if (c=='\n') { ++screenRow; Need(screenRow<25); return; }
    /* Exactly filling column 80 would auto-wrap the firmware console. */
    Need(screenCol<79);
    screen[screenRow][screenCol++]=c;
}
/* Only the EFI Print formats used by the production photo and CPU_ON banner. */
UINTN EFIAPI Print(CONST CHAR16 *fmt,...)
{
    va_list args;
    va_start(args,fmt);
    while (*fmt) {
        unsigned c=*fmt++;
        if (c!='%') { putChar((char)c); continue; }
        unsigned width=0;
        while (*fmt>='0' && *fmt<='9') width=10*width+(*fmt++-'0');
        int wide=(*fmt=='L');
        if (wide) ++fmt;
        c=*fmt++;
        if (c=='s') {
            const CHAR16 *s=va_arg(args,const CHAR16 *);
            while (*s) putChar((char)*s++);
        } else {
            Need(c=='x' || c=='u');
            unsigned long long value=wide ? va_arg(args,UINT64) : va_arg(args,UINT32);
            char number[32];
            int n=snprintf(number,sizeof(number),c=='x'?"%0*llX":"%0*llu",(int)width,value);
            Need(n>0 && (size_t)n<sizeof(number));
            for (int i=0;i<n;++i) putChar(number[i]);
        }
    }
    va_end(args);
    return 1;
}
INTN EFIAPI CompareMem(CONST VOID *left,CONST VOID *right,UINTN bytes) { return memcmp(left,right,bytes); }
UINT64 EFIAPI GetPerformanceCounter(VOID)
{
    ++counterReads;
    if (smcs && fault==STALLED_COUNTER) return counter;
    if (smcs && fault==REVERSED_COUNTER) return counter--;
    counter+=26000; /* 1 ms, including successful completion observations */
    return counter;
}

VOID *EFIAPI AllocatePool(UINTN bytes)
{
    Need(bytes < 1024*1024);
    VOID *p=legacyPool(bytes);
    if (p) ++outstandingPools;
    return p;
}
VOID EFIAPI FreePool(VOID *p)
{
    Need(outstandingPools>0 && p);
    --outstandingPools;
    legacyFree(p);
}
static EFI_STATUS EFIAPI fixtureMap(UINTN *bytes,EFI_MEMORY_DESCRIPTOR *d,UINTN *key,UINTN *stride,UINT32 *version)
{
    if (fault==STRIDE_OVERFLOW) {
        Need(d==NULL);
        *stride=MAX_UINTN/8+1; *bytes=sizeof(*d);
        return EFI_BUFFER_TOO_SMALL;
    }
    if (d && (fault==MAP_STUCK || (fault==MAP_GROWS && mapRetries==0))) {
        ++mapRetries; Need(mapRetries<=3); *bytes+=sizeof(*d); *stride=sizeof(*d);
        return EFI_BUFFER_TOO_SMALL;
    }
    if (d && fault==MALFORMED_STRIDE) {
        UINTN n=sizeof(*d)+1;
        Need(*bytes>=2*n);
        EFI_MEMORY_DESCRIPTOR desc={.Type=EfiReservedMemoryType,.NumberOfPages=2,.PhysicalStart=BASE};
        memcpy(d,&desc,sizeof(desc)); desc.PhysicalStart+=8192;
        memcpy((UINT8*)d+n,&desc,sizeof(desc));
        *bytes=2*n; *stride=n;
        return EFI_SUCCESS;
    }
    return legacyMap(bytes,d,key,stride,version);
}

#include "GicSgiProbe.c"

static A55_CPU cpu;
STATIC VOID A55ReadCpu(A55_CPU *c) { *c=cpu; }

static GIC_DIAG_WITNESS *witness(unsigned lp)
{
    Need(lp>=1 && lp<=6);
    return (VOID*)(UINTN)(BASE+(lp-1)*ARENA_BYTES+0x2000);
}
UINT32 EFIAPI MmioRead32(UINTN address)
{
    ++mmioReads;
    if (address==DIST+0x800) { ++readsTarget; return 0x32105400U|targets[0]; }
    if (address==CPU_IF) { ++readsCtlr; return 1; }
    if (address==CPU_IF+4) { ++readsPmr; return 0xf8; }
    fprintf(stderr,"unexpected BSP MMIO read %lx\n",(unsigned long)address);
    Need(0); return 0;
}
VOID EFIAPI ArmMonitorCall(ARM_MONITOR_ARGS *args)
{
    unsigned lp=++smcs;
    Need(lp<=6 && args->Arg0==0xc4000003 && args->Arg1==(lp==6?0x100U:lp));
    Need(args->Arg2==BASE+(lp-1)*ARENA_BYTES+4096);
    for (unsigned n=3;n<18;n++) Need(((UINTN*)args)[n]==0);
    Need(allocations>=lp && cacheWrites>=lp && icacheCalls>=lp);
    const GIC_DIAG_CONFIG *cfg=(const VOID*)(UINTN)(args->Arg2+GIC_DIAG_PATCH_OFFSET);
    GIC_DIAG_WITNESS *w=witness(lp);
    Need(cfg->Magic==GIC_DIAG_CONFIG_MAGIC && cfg->Selector==args->Arg1 && cfg->Cookie && cfg->Witness==(UINTN)w);
    Need(!w->Commit && !w->Ack);
    entryTicks[lp]=counter;
    args->Arg0=0;
    if (fault==SMC_REJECT && lp==faultArg) { args->Arg0=MAX_UINTN; return; }
    if (lp==1 && (fault==NO_COMMIT || fault==STALLED_COUNTER || fault==REVERSED_COUNTER)) return;
    if (lp==faultArg && fault==GUARD_POST) ((UINT64*)(UINTN)BASE)[1]^=1;
    if (lp==faultArg && fault==MAP_POST) *pte(BASE)&=~TT_PXN_MASK;
    w->Magic=GIC_DIAG_MAGIC; w->Cookie=cfg->Cookie; w->Selector=cfg->Selector;
    w->Midr=lp<4?0x411fd050U:lp<6?0x412fd0a1U:0x531f0030U;
    w->Mpidr=lp==6?0x80000100U:0x81000000U+(lp<<8);
    w->CurrentEl=4; w->Sctlr=0xc5083a; w->Cntfrq=26000000;
    w->RawTarget=0xa5476900U|targets[lp]; w->Target=targets[lp];
    w->RawCtlr=0; w->RawPmr=0x88;
    if (!w->Target) w->Status=GIC_DIAG_ZERO;
    else if (w->Target&(w->Target-1)) w->Status=GIC_DIAG_MULTI;
    if (lp==6) {
        if (fault==AP_BAD_ID) { w->Status=GIC_DIAG_IDENTITY; }
        if (fault==BAD_M4_MT) w->Mpidr|=BIT24;
        if (fault==BAD_M4_IMPLEMENTER) w->Midr^=BIT24;
        if (fault==BAD_EL) w->CurrentEl=8;
        if (fault==AP_BAD_COOKIE) ++w->Cookie;
    }
    w->Commit=GIC_DIAG_COMMIT;
}
VOID DiagSync(VOID) {}

/* Model the AP's readbacks and verdict independently of ArmDetail(). */
static void setupFixture(GIC_DIAG_WITNESS *w,unsigned lp)
{
    w->ReadyCtlr=fault==GOOD_CTLR ? 0x401 : 1;
    w->ReadyPmr=fault==GOOD_PMR ? faultArg : 0xf0;
    w->ReadyEn0=fault==GOOD_EN0 ? faultArg : 0xff;
    w->ReadyPrio1=0xc0808080;
    if (lp==3) {
        if (fault==ARM_DETAIL || fault==MIXED_MISSING) {
            unsigned sub=fault==MIXED_MISSING ? 4 : faultArg;
            if (sub&1) w->ReadyCtlr=0;
            if (sub&2) w->ReadyPmr=0xc0;
            if (sub&4) w->ReadyPrio1|=0x00004000;
            if (sub&8) w->ReadyPrio1|=0x00400000;
            if (sub&16) w->ReadyEn0=0x1f;
            if (sub&32) w->ReadyTimer|=1;
            if (sub&64) w->ReadyTimer|=2;
            if (sub&128) w->BspInterface=8;
            w->SetupDetail=sub;
        }
        if (fault==MISSING_ENABLE) { w->ReadyEn0&=~(1U<<faultArg); w->SetupDetail=16; }
        if (fault==EOI_SPLIT) { w->ReadyCtlr=0x201; w->SetupDetail=1; }
        if (fault==BELOW_FENCE) { w->ReadyPmr=0xa0; w->SetupDetail=2; }
        if (fault==ARM_FALSE_PASS) w->ReadyCtlr=0;
        if (fault==ARM_FALSE_FAIL) w->SetupDetail=2;
        if (fault==ARM_DETAIL_LIE) { w->ReadyEn0=0x1f; w->SetupDetail=1; }
        if (fault==ARM_BAD_WIDTH) {
            switch (faultArg) {
            case 1: w->ReadyCtlr|=1ULL<<32; break;
            case 2: w->ReadyPmr|=0x100; break;
            case 3: w->ReadyEn0|=1ULL<<32; break;
            case 4: w->ReadyPrio1|=1ULL<<32; break;
            case 5: w->ReadyTimer=4; break;
            default: Need(0);
            }
        }
    }
    if (w->SetupDetail || (fault==BAD_ARM && lp==faultArg)) w->Status|=GIC_DIAG_SETUP;
}

VOID DiagWake(VOID)
{
    for (unsigned cpuId=1;cpuId<=smcs;cpuId++) {
        GIC_DIAG_WITNESS *w=witness(cpuId);
        if (w->Command!=GIC_DIAG_ARM || w->Ack==GIC_DIAG_ARM) continue;
        Need(smcs==6 && w->BspInterface==senderInterface);
        if ((fault==MISSING_ARM && cpuId==faultArg) || (fault==MIXED_MISSING && cpuId==2)) continue;
        setupFixture(w,cpuId);
        w->Ack=GIC_DIAG_ARM; ++arms;
    }
}

static void receive(GIC_DIAG_WITNESS *w,unsigned id,unsigned sender)
{
    unsigned token=(sender<<10)|id;
    ++w->Total; ++w->Count[id];
    w->LastIar=w->LastById[id]=token;
}
static void seal(GIC_DIAG_WITNESS *w,unsigned id,unsigned round)
{
    Need(round==1 || round==2);
    Need(w->Command==round && w->Ack==(round==1?GIC_DIAG_ARM:1));
    unsigned token=(senderInterface<<10)|GIC_DIAG_FENCE;
    if (fault==WRONG_FENCE && id==faultArg) token^=1U<<10;
    w->FenceIar[round-1]=token; ++w->FenceCount[round-1];
    GIC_DIAG_ROUND *r=&w->Round[round-1];
    *r=(GIC_DIAG_ROUND){.Total=w->Total,.LastIar=w->LastIar,.Other=w->Other,
        .Count1=w->Count[GIC_DIAG_SGI1],.Count6=w->Count[GIC_DIAG_SGI6],
        .Iar1=w->LastById[GIC_DIAG_SGI1],.Iar6=w->LastById[GIC_DIAG_SGI6]};
    w->FrozenTotal=w->Total;
    if (fault==OVERSIZE_ROUND && id==faultArg && round==2) {
        r->Total+=(1ULL<<32);
        w->FrozenTotal=r->Total;
    }
    if (id==faultArg && fault==FROZEN_COUNT) ++w->FrozenTotal;
    if (id==faultArg && fault==DOUBLE_FENCE) ++w->FenceCount[round-1];
    if (fault!=STALE_ACK || id!=faultArg) w->Ack=round;
}

UINT32 EFIAPI MmioWrite32(UINTN address,UINT32 value)
{
    Need(address==DIST+0xf00 && arms==6 && (value&~0xff000fU)==0);
    unsigned id=value&15, mask=(value>>16)&255;
    if (id==GIC_DIAG_FENCE) {
        unsigned apMask=0;
        for (unsigned lp=1;lp<=6;lp++) apMask|=targets[lp];
        Need(mask==apMask);
        ++fences; Need(fences==sends);
        for (unsigned lp=1;lp<=6;lp++) if (fault!=MISSING_FENCE || lp!=faultArg) seal(witness(lp),lp,fences);
        if (fault==LATE_GUARD && fences==2) ((UINT64*)(UINTN)BASE)[0]^=1;
        if (fault==PRIOR_RECORD_CHANGED && fences==2) witness(faultArg)->RawTarget^=1;
        if (fault==PRIOR_ROUND_CHANGED && fences==2) ++witness(faultArg)->Round[0].Count6;
        if (fault==PRIOR_ARM_CHANGED && fences==2) witness(faultArg)->ReadyEn0^=1;
    } else {
        ++sends;
        unsigned dest=sends==1?1:6;
        Need(sends<=2 && id==(sends==1?GIC_DIAG_SGI1:GIC_DIAG_SGI6) && mask==targets[dest]);
        if (fault==LATE_SGI1) {
            if (sends==1) return value;  /* Not delivered before the first observation fence. */
            receive(witness(1),GIC_DIAG_SGI1,senderInterface);
        }
        if (fault!=MISSING_DATA || dest!=faultArg) {
            unsigned delivered=(fault==WRONG_CORE && dest==faultArg)?3:dest;
            receive(witness(delivered),id,senderInterface^((fault==WRONG_SENDER && dest==faultArg)?1U:0));
            if (fault==EXTRA_DATA && dest==faultArg) receive(witness(delivered),id,senderInterface);
        }
    }
    return value;
}

struct testcase {
    const char *name;
    enum fault fault;
    unsigned argument;
    EFI_STATUS expected;
    const char *stage;
};

static void configure(const struct testcase *tc)
{
    fault=tc->fault; faultArg=tc->argument;
    Need(mmap((VOID*)0x92010000,65536,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0)==(VOID*)0x92010000);
    Need(mmap((VOID*)(UINTN)BASE,ALL_ARENAS,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0)==(VOID*)(UINTN)BASE);
    nextTable=0x92011000;
    cpu=(A55_CPU){4,5,25,0x92010000,0xff00,0x81000000,0x411fd050};
    Hob.H.Header.HobLength=sizeof(Hob);
    Hob.A.CpuCount=8; Hob.A.CounterFrequency=frequency=26000000;
    for (unsigned lp=0;lp<6;lp++) Hob.A.CpuMpidr[lp]=lp;
    Hob.A.CpuMpidr[6]=0x100; Hob.A.CpuMpidr[7]=0x101;
    Hob.A.GicBase[N976N_ACPI_GICD]=DIST; Hob.A.GicBase[N976N_ACPI_GICC]=CPU_IF;
    Hob.A.BspInterfaceNumber=senderInterface;
    BS.AllocatePages=alloc; BS.GetMemoryMap=fixtureMap; BS.LocateProtocol=locate;
    DS.SetMemorySpaceAttributes=setattrs; DS.GetMemorySpaceDescriptor=getdesc;
    Attr.GetMemoryAttributes=getattrs;
    *pte(DIST)=DIST|3|TT_AF|TT_PXN_MASK|TT_UXN_MASK;
    *pte(CPU_IF)=CPU_IF|3|TT_AF|TT_PXN_MASK|TT_UXN_MASK;
    switch (fault) {
    case BAD_HOB: duplicateHob=1; break;
    case BAD_TIMER: frequency=24000000; break;
    case WRONG_SELECTOR: Hob.A.CpuMpidr[6]=6; break;
    case BSP_MAPPING: *pte(DIST)|=BIT2; break;
    case BSP_GIC_MISMATCH: Hob.A.BspInterfaceNumber=0; break;
    case BSP_RAW_ZERO: targets[0]=0; break;
    case AP_RAW_ZERO: targets[faultArg]=0; break;
    case AP_RAW_MULTI: targets[faultArg]=0x60; break;
    case AP_RAW_DUP: targets[6]=targets[faultArg]; break;
    case GUARD_PRE: corruptPrepare=faultArg; break;
    case MAP_PRE: mappingMode=faultArg; break;
    case ALLOC_OVERLAP: allocOverlap=1; break;
    case ALLOC_OUTSIDE: allocOutside=1; break;
    case NO_POOL: poolFail=1; break;
    case BAD_OWNERSHIP: reserveMode=faultArg; break;
    case SPLIT_OWNERSHIP: reserveMode=5; break;
    default: break;
    }
}

static const char *lineStarting(const char *prefix)
{
    for (unsigned i=0;i<screenRow;i++)
        if (!strncmp(screen[i],prefix,strlen(prefix))) return screen[i];
    return NULL;
}

static void checkArmScreen(void)
{
    Need(screenRow==20); /* Final newline included. */
    const char *line=lineStarting("ARM ");
    Need(line);
    if (!mArmIssued) { Need(!strcmp(line,"ARM --")); return; }
    if (fault==MISSING_ARM) { Need(!strcmp(line,"ARM 3:--")); return; }
    if (fault==MIXED_MISSING) {
        Need(!strcmp(line,"ARM 3:00000001/F0/000000FF/C080C080/0/04 2:--"));
        return;
    }
    if (!strncmp(line,"ARM 3:",6)) {
        GIC_DIAG_WITNESS *w=witness(3);
        char expected[80];
        snprintf(expected,sizeof(expected),"ARM 3:%08X/%02X/%08X/%08X/%X/%02X",
                 (unsigned)w->ReadyCtlr,(unsigned)(w->ReadyPmr&255),(unsigned)w->ReadyEn0,
                 (unsigned)w->ReadyPrio1,(unsigned)(w->ReadyTimer&3),(unsigned)w->SetupDetail);
        Need(!strcmp(line,expected));
        return;
    }
    unsigned ctl=fault==GOOD_CTLR ? 0x401 : 1;
    unsigned pmr=fault==GOOD_PMR ? faultArg : 0xf0;
    unsigned en=fault==GOOD_EN0 ? faultArg : 0xff;
    char expected[80];
    snprintf(expected,sizeof(expected),"ARM 1:%08X/%02X/%08X/C0808080/0/00 6:%08X/%02X/%08X/C0808080/0/00",
             ctl,pmr,en,ctl,pmr,en);
    Need(!strcmp(line,expected));
}

static void verify(const struct testcase *tc)
{
    configure(tc);
    EFI_STATUS result=Finish(Run(fault==WRONG_PROFILE?1:0));
    if (tc->expected!=result)
        fprintf(stderr,"%s: expected %lx got %lx, smcs %u sends %u observed %x\n",tc->name,
                (unsigned long)tc->expected,(unsigned long)result,smcs,sends,mObserved);
    Need(tc->expected==result);
    Need(outstandingPools==0);
    Need(readsTarget==readsCtlr && readsCtlr==readsPmr && readsTarget<=1);
    if (tc->stage) {
        unsigned i=0;
        for (;tc->stage[i];++i) Need(mStage[i]==(unsigned char)tc->stage[i]);
        Need(!mStage[i]);
    }
    Show(result);
    checkArmScreen();
    if (!EFI_ERROR(result)) {
        Need(arms==6 && sends==2 && fences==2 && readsTarget==1 && mObserved==0x7f);
        Need(mCore[0].Raw.RawTarget==(0x32105400U|targets[0]));
        Need(mCore[0].Raw.RawCtlr==1 && mCore[0].Raw.RawPmr==0xf8);
        Need(mCore[0].Raw.Cookie && mCore[0].Raw.Cookie==mCore[0].Cookie && mCore[0].Raw.Commit==GIC_DIAG_COMMIT);
        Need(mAttempted==0x7e && mPass[0]==0x7e && mPass[1]==0x7e);
        Need(mGuardMask==0x7e && mMapMask==0x7e && mSender==senderInterface);
        Need((mCore[1].Raw.Mpidr&0xff00ffffffULL)==(mCore[6].Raw.Mpidr&0xff00ffffffULL));
        Need(mCore[1].Raw.Mpidr!=mCore[6].Raw.Mpidr && mCore[6].Raw.Midr==0x531f0030);
        for (unsigned lp=1;lp<=6;lp++) {
            Need(mCore[lp].WaitUs>0 && entryTicks[lp]>0);
            Need(mCore[lp].Raw.RawTarget==(0xa5476900U|targets[lp]));
            Need(mCore[lp].Raw.Cookie==mCore[lp].Cookie);
        }
        Need(Run(0)==EFI_ALREADY_STARTED && smcs==6 && allocations==6);
    }
    if (fault<=BSP_MAPPING && fault!=GOOD) Need(!smcs && !allocations && !readsTarget);
    if (fault>=BSP_RAW_ZERO && fault<=BAD_EL) {
        Need(!arms && !sends && mObserved==0x7f && smcs==6);
        if (fault==AP_RAW_ZERO || fault==AP_RAW_MULTI) {
            Need(mCore[faultArg].Raw.RawCtlr==0 && mCore[faultArg].Raw.RawPmr==0x88);
            Need(mCore[faultArg].Fault==(fault==AP_RAW_ZERO?GIC_DIAG_ZERO:GIC_DIAG_MULTI));
        }
        if (fault==AP_RAW_DUP) Need(mCore[faultArg].Fault==DIAG_DUP && mCore[6].Fault==DIAG_DUP);
        if (fault==BSP_GIC_MISMATCH) Need(mCore[0].Fault==DIAG_BSP_ID);
    }
    if (fault==MAP_STUCK) Need(mapRetries==3 && !cacheWrites && !smcs);
    if (fault==MAP_GROWS) Need(mapRetries==1);
    if (fault==NO_COMMIT) Need(mCore[1].WaitUs>=500000 && !sends && smcs==1);
    if (fault==STALLED_COUNTER) Need(counterReads>=200000 && counterReads<200100);
    if (fault==REVERSED_COUNTER) Need(counterReads<8);
    if (fault==MISSING_ARM || fault==BAD_ARM) Need(!sends);
    if (fault>=ARM_DETAIL && fault<=ARM_BAD_WIDTH) {
        Need(arms==6 && !sends && !fences && mArmed==0x7e);
        Need(mCore[3].Fault & GIC_DIAG_SETUP);
        Need(!strncmp(lineStarting("ARM "),"ARM 3:",6));
        if (fault==ARM_DETAIL) Need(mCore[3].Arm.Detail==faultArg);
        if (fault==MISSING_ENABLE) Need(mCore[3].Arm.En0==(0xffU ^ (1U<<faultArg)) && mCore[3].Arm.Detail==16);
        if ((fault>=ARM_FALSE_PASS && fault<=ARM_BAD_WIDTH) || (fault==ARM_DETAIL && (faultArg&128)))
            Need(mCore[3].Fault & DIAG_RECORD);
        else Need(!(mCore[3].Fault & DIAG_RECORD));
    }
    if (fault==MIXED_MISSING) Need(!sends && !(mArmed&4) && mCore[3].Fault==GIC_DIAG_SETUP);
    if (fault==PRIOR_ARM_CHANGED) Need(mGuardMask==(0x7eU^(1U<<faultArg)) && mCore[faultArg].Arm.En0==0xff);
    if (fault==OVERSIZE_ROUND) {
        Need(mPass[1]==(0x7eU^(1U<<faultArg)));
        Need(strstr(lineStarting("4   "),"OVF"));
    }
    if (fault==MISSING_FENCE || fault==STALE_ACK) Need(mAck[0]==(0x7eU^(1U<<faultArg)) && sends==1);
    if (fault==WRONG_FENCE) Need(mBadFence[0]&(1U<<faultArg));
    if (fault==SMC_REJECT) Need(smcs==faultArg && !arms);
    if (fault==LATE_SGI1) {
        Need(fences==2 && mAck[0]==0x7e && mAck[1]==0x7e);
        Need(mPass[0]==0x7c && mPass[1]==0x7c);
        Need(mCore[1].Round[0].Count1==0 && mCore[1].Round[1].Count1==1);
        Need(mCore[6].Round[1].Count6==1);
    }
    if (fault==MISSING_DATA || fault==WRONG_CORE) {
        unsigned failed=(1U<<faultArg) | (fault==WRONG_CORE ? 1U<<3 : 0);
        unsigned affected=faultArg==1 ? 0U : 1U;
        Need(mPass[affected]==(0x7eU & ~failed));
        Need(mPass[1-affected]==0x7e);
    }
}

#define BAD EFI_COMPROMISED_DATA
#define SECURITY EFI_SECURITY_VIOLATION
static const struct testcase caseset[]={
    {"seven distinct shuffled targets and nonzero BSP sender",GOOD,0,EFI_SUCCESS,"DONE"},
    {"wrong platform profile",WRONG_PROFILE,0,EFI_UNSUPPORTED,"ADMIT"},
    {"duplicate HOB",BAD_HOB,0,EFI_NOT_FOUND,"ADMIT"},
    {"CPU6 DT selector differs",WRONG_SELECTOR,0,EFI_ACCESS_DENIED,"ADMIT"},
    {"timer frequency differs",BAD_TIMER,0,EFI_UNSUPPORTED,"ADMIT"},
    {"device MMIO PTE mismatch",BSP_MAPPING,0,SECURITY,"ADMIT"},
    {"CPU0 banked target zero",BSP_RAW_ZERO,0,BAD,"TARGETS"},
    {"CPU0 differs from HOB interface",BSP_GIC_MISMATCH,0,BAD,"TARGETS"},
    {"CPU6 banked target zero",AP_RAW_ZERO,6,BAD,"TARGETS"},
    {"CPU1 banked target multibit",AP_RAW_MULTI,1,BAD,"TARGETS"},
    {"CPU6 target collides with CPU0",AP_RAW_DUP,0,BAD,"TARGETS"},
    {"CPU6 target collides with CPU1",AP_RAW_DUP,1,BAD,"TARGETS"},
    {"unexpected AP identity status",AP_BAD_ID,0,BAD,"TARGETS"},
    {"mismatched per-attempt cookie",AP_BAD_COOKIE,0,BAD,"TARGETS"},
    {"M4 incorrect MT",BAD_M4_MT,0,BAD,"TARGETS"},
    {"M4 incorrect implementer",BAD_M4_IMPLEMENTER,0,BAD,"TARGETS"},
    {"AP entered unexpected EL",BAD_EL,0,BAD,"TARGETS"},
    {"changed preparation outer guard",GUARD_PRE,1,SECURITY,NULL},
    {"changed preparation code",GUARD_PRE,2,SECURITY,NULL},
    {"changed initial witness",GUARD_PRE,4,SECURITY,NULL},
    {"code mapping lost RO",MAP_PRE,1,SECURITY,NULL},
    {"witness/guard mapping lost PXN",MAP_PRE,2,SECURITY,NULL},
    {"UEFI memory attributes differ",MAP_PRE,7,SECURITY,NULL},
    {"duplicate AP allocation",ALLOC_OVERLAP,0,SECURITY,NULL},
    {"arena exceeds bootstrap heap",ALLOC_OUTSIDE,0,SECURITY,NULL},
    {"wrong allocation type",BAD_OWNERSHIP,1,SECURITY,NULL},
    {"runtime attribute on AP page",BAD_OWNERSHIP,2,SECURITY,NULL},
    {"partial reservation",BAD_OWNERSHIP,3,SECURITY,NULL},
    {"duplicate coverage",BAD_OWNERSHIP,4,SECURITY,NULL},
    {"split reserved descriptors",SPLIT_OWNERSHIP,0,EFI_SUCCESS,"DONE"},
    {"EFI map pool allocation failed",NO_POOL,0,SECURITY,NULL},
    {"EFI map grew once",MAP_GROWS,0,EFI_SUCCESS,"DONE"},
    {"bounded EFI map growth",MAP_STUCK,0,SECURITY,NULL},
    {"EFI descriptor stride times eight would overflow",STRIDE_OVERFLOW,0,SECURITY,NULL},
    {"misaligned descriptor stride",MALFORMED_STRIDE,0,SECURITY,NULL},
    {"partial progress PSCI rejection",SMC_REJECT,4,EFI_DEVICE_ERROR,"CPU_ON"},
    {"guard corruption after SMC",GUARD_POST,4,SECURITY,"POSTCHECK"},
    {"PTE corruption after SMC",MAP_POST,4,SECURITY,"POSTCHECK"},
    {"AP completion timeout",NO_COMMIT,0,EFI_TIMEOUT,"RAW"},
    {"stalled timer finite wait",STALLED_COUNTER,0,EFI_DEVICE_ERROR,"RAW"},
    {"backwards timer",REVERSED_COUNTER,0,EFI_DEVICE_ERROR,"RAW"},
    {"silent AP during arm",MISSING_ARM,3,EFI_TIMEOUT,"ARM"},
    {"AP setup refusal",BAD_ARM,3,EFI_DEVICE_ERROR,"ARM"},
    {"CPU1 SGI missed",MISSING_DATA,1,BAD,"RESULT"},
    {"CPU6 SGI missed",MISSING_DATA,6,BAD,"RESULT"},
    {"CPU1 SGI received by CPU3",WRONG_CORE,1,BAD,"RESULT"},
    {"CPU6 SGI received by CPU3",WRONG_CORE,6,BAD,"RESULT"},
    {"CPU6 SGI sender bits incorrect",WRONG_SENDER,6,BAD,"RESULT"},
    {"CPU1 SGI received twice",EXTRA_DATA,1,BAD,"RESULT"},
    {"no fence at spectator CPU4",MISSING_FENCE,4,EFI_TIMEOUT,"SGI1"},
    {"wrong source in CPU1 fence IAR",WRONG_FENCE,1,BAD,"SGI1"},
    {"stale round ACK at CPU2",STALE_ACK,2,EFI_TIMEOUT,"SGI1"},
    {"late guard violation at finish",LATE_GUARD,0,SECURITY,"POSTCHECK"},
    {"frozen counter disagrees with sealed snapshot",FROZEN_COUNT,4,BAD,"SGI1"},
    {"two fence tokens at the same endpoint",DOUBLE_FENCE,6,BAD,"SGI1"},
    {"late AP change to an immutable raw sample",PRIOR_RECORD_CHANGED,2,SECURITY,"POSTCHECK"},
    {"round one snapshot overwritten during round two",PRIOR_ROUND_CHANGED,1,SECURITY,"POSTCHECK"},
    {"delayed CPU1 SGI arrives in CPU6 round",LATE_SGI1,0,BAD,"RESULT"},
    {"four priority bits PMR E0 with en0 FF",GOOD_PMR,0xe0,EFI_SUCCESS,"DONE"},
    {"five priority bits PMR F0 with en0 FF",GOOD_PMR,0xf0,EFI_SUCCESS,"DONE"},
    {"unrelated CTLR bits tolerated in combined EOI mode",GOOD_CTLR,0,EFI_SUCCESS,"DONE"},
    {"only three used SGIs enabled",GOOD_EN0,0xe0,EFI_SUCCESS,"DONE"},
    {"upper enable bits retained on the ARM line",GOOD_EN0,0xff0000ff,EFI_SUCCESS,"DONE"},
    {"ARM detail disabled CTLR",ARM_DETAIL,1,EFI_DEVICE_ERROR,"ARM"},
    {"ARM detail PMR equals fence",ARM_DETAIL,2,EFI_DEVICE_ERROR,"ARM"},
    {"ARM detail SGI5 ties fence",ARM_DETAIL,4,EFI_DEVICE_ERROR,"ARM"},
    {"ARM detail SGI6 ties fence",ARM_DETAIL,8,EFI_DEVICE_ERROR,"ARM"},
    {"ARM detail enable group",ARM_DETAIL,16,EFI_DEVICE_ERROR,"ARM"},
    {"ARM detail physical timer still enabled",ARM_DETAIL,32,EFI_DEVICE_ERROR,"ARM"},
    {"ARM detail virtual timer still enabled",ARM_DETAIL,64,EFI_DEVICE_ERROR,"ARM"},
    {"ARM detail bad BSP interface",ARM_DETAIL,128,EFI_DEVICE_ERROR,"ARM"},
    {"ARM detail combines all seven hardware predicates",ARM_DETAIL,127,EFI_DEVICE_ERROR,"ARM"},
    {"missing SGI5 enable",MISSING_ENABLE,5,EFI_DEVICE_ERROR,"ARM"},
    {"missing SGI6 enable",MISSING_ENABLE,6,EFI_DEVICE_ERROR,"ARM"},
    {"missing fence SGI7 enable",MISSING_ENABLE,7,EFI_DEVICE_ERROR,"ARM"},
    {"split EOI mode incompatible with EOIR-only completion",EOI_SPLIT,0,EFI_DEVICE_ERROR,"ARM"},
    {"PMR below fence",BELOW_FENCE,0,EFI_DEVICE_ERROR,"ARM"},
    {"AP claims success for a disabled interface",ARM_FALSE_PASS,0,EFI_DEVICE_ERROR,"ARM"},
    {"AP reports PMR failure with valid readbacks",ARM_FALSE_FAIL,0,EFI_DEVICE_ERROR,"ARM"},
    {"AP failure detail identifies wrong predicate",ARM_DETAIL_LIE,0,EFI_DEVICE_ERROR,"ARM"},
    {"impossible upper bits of ready CTLR",ARM_BAD_WIDTH,1,EFI_DEVICE_ERROR,"ARM"},
    {"impossible upper bits of ready PMR",ARM_BAD_WIDTH,2,EFI_DEVICE_ERROR,"ARM"},
    {"impossible upper bits of ready enable",ARM_BAD_WIDTH,3,EFI_DEVICE_ERROR,"ARM"},
    {"impossible upper bits of ready priority",ARM_BAD_WIDTH,4,EFI_DEVICE_ERROR,"ARM"},
    {"undefined timer summary bits",ARM_BAD_WIDTH,5,EFI_DEVICE_ERROR,"ARM"},
    {"sealed ARM raw evidence changed after ACK",PRIOR_ARM_CHANGED,2,SECURITY,"POSTCHECK"},
    {"failed and unacknowledged APs share the ARM summary",MIXED_MISSING,0,EFI_TIMEOUT,"ARM"},
    {"oversized round counts marked on one line",OVERSIZE_ROUND,4,BAD,"RESULT"},
};

int main(void)
{
    setvbuf(stdout,NULL,_IONBF,0);
    for (unsigned i=0;i<sizeof(caseset)/sizeof(caseset[0]);i++) {
        pid_t child=fork(); Need(child>=0);
        if (!child) { verify(&caseset[i]); _exit(0); }
        int status=0;
        Need(waitpid(child,&status,0)==child);
        if (!WIFEXITED(status) || WEXITSTATUS(status)) {
            fprintf(stderr,"failed case %s (wait %d)\n",caseset[i].name,status);
            return 1;
        }
        printf("OK %s\n",caseset[i].name); ++cases;
    }
    printf("PASS %u cases\n",cases);
    return 0;
}
