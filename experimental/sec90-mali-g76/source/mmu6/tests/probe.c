/* SPDX-License-Identifier: GPL-2.0
 * Compile real KMDF resource, map, D0 and release callbacks against strict
 * host stubs. run.py extracts the unmodified section ending before DeviceAdd.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "../irq/Probe.h"
typedef void *WDFINTERRUPT;
static int token,jobToken;
static void *mmuDevice;
#define WdfInterruptGetDevice(q) ((q)==&token || (q)==&jobToken ? mmuDevice : (q))
#define KEY_ENUMERATE_SUB_KEYS 8
#define KEY_QUERY_VALUE 1
#define STATUS_OBJECT_NAME_NOT_FOUND (-9)
#define JOB(o) pages[5][(o)/4]
#define MMU(o) pages[4][(o)/4]
#define DISPATCH_LEVEL 2
#define CmResourceTypeInterrupt 2
#define CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE 0
static void WdfInterruptAcquireLock(void *);
static void WdfInterruptReleaseLock(void *);
typedef void *PVOID, *WDFDEVICE;
typedef int NTSTATUS, BOOLEAN, WDF_POWER_DEVICE_STATE, WDFKEY;
typedef unsigned int ULONG, *PULONG;
typedef unsigned char *PUCHAR;
typedef const wchar_t *UNICODE_STRING;
typedef struct { long long QuadPart; } LARGE_INTEGER, PHYSICAL_ADDRESS;
typedef struct {
    unsigned Type, ShareDisposition, Flags;
    struct { struct { PHYSICAL_ADDRESS Start; ULONG Length; } Memory; struct {unsigned Vector,Level,Affinity;} Interrupt; } u;
} Desc, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
typedef struct { unsigned count; Desc desc[9]; } Resources, *WDFCMRESLIST;
#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS 0
#define STATUS_DEVICE_NOT_READY (-1)
#define STATUS_INVALID_DEVICE_STATE (-2)
#define STATUS_INSUFFICIENT_RESOURCES (-3)
#define STATUS_DEVICE_CONFIGURATION_ERROR (-4)
#define PAGE_READONLY 2u
#define PAGE_NOCACHE 512u
#define WdfPowerDeviceD3Final 5
#define PowerActionNone 0
#define PASSIVE_LEVEL 0
#define CmResourceTypeMemory 3
#define CmResourceShareDeviceExclusive 1
#define CM_RESOURCE_MEMORY_READ_ONLY 1
#define PLUGPLAY_REGKEY_DEVICE 1
#define KEY_CREATE_SUB_KEY 4
#define KEY_SET_VALUE 2
#define REG_OPTION_VOLATILE 1
#define REG_CREATED_NEW_KEY 1
#define REG_BINARY 3
#define WDF_NO_OBJECT_ATTRIBUTES NULL
#define WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(t,n) static t *n(WDFDEVICE d){return d;}
#define RtlZeroMemory(x,y) memset((x),0,(y))
#define RTL_CONSTANT_STRING(x) (x)
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define NT_SUCCESS(x) ((x)>=0)
#define WdfCmResourceListGetCount(r) ((r)->count)
#define WdfCmResourceListGetDescriptor(r,i) (&(r)->desc[i])
#define KeGetCurrentIrql() m.irql
#define WdfDeviceGetSystemPowerAction(d) m.powerAction
#define KeQuerySystemTimePrecise(p) ((p)->QuadPart=0x123456789abcdefLL)
#define KeQueryInterruptTime() 0x23456789aULL

#define PAGE_READWRITE 4u
#define CM_RESOURCE_MEMORY_READ_WRITE 0
typedef unsigned long long ULONGLONG;
#include "shared.inc"
static struct {
    unsigned irql, powerAction, mapped, attempts, failMap, reads[6], inject[6], value, replaceAttr;
    unsigned irqFail, create, open, volatileExists, failKey, writes, commands, injected, lost;
    unsigned noAck, dirty, staticPll, stall, freeze, torn, late, hold, rollover, counterReads;
    unsigned ack, rawReads, lastGpu, sticky, afterReset, resetAfterCmd, noPowerIrq;
    unsigned active, startDelay, stopDelay, alternate, fall;
    unsigned waitMode, proofFault, sleeps, rejectOnly;
    unsigned statusSample[2], statusReads[2], maskStatus, transient, faultPhase, faultField, faultHit;
    unsigned proofRace, raceReads, raceHit, postStatus, sawClear, timedPhoto, postMode, omitOff;
    unsigned postJob,postReads,jobMode,jobWrites,jobDelay,jobAttempts,jobSleeps,jobFault,jobReads,fence;
    unsigned stale, testDelivery, testStep, testDelay, testAttempts, testWrites;
    unsigned lock,delivery,delay,masks,interrupts,irqReads,missed;
    unsigned prefix[215][3];
    unsigned gpuTrace[1024], writesAtRead[1024], tilerStartsAt, ackStartsAt;
    ULONGLONG now;
    G76Report report[2];
} m;
static ULONG pages[6][3072];
#define GPU(a) pages[2][(a)/4]
static ULONGLONG KeQueryInterruptTimePrecise(ULONGLONG *qpc){ *qpc=m.now;return m.now; }
static void KeStallExecutionProcessor(unsigned us)
{
    assert(us==10 && !m.lock);
    if(!m.freeze) m.now+=m.late?300000:us*10;
    if(!m.stall && (GPU(0x34)&0x40)) GPU(0x90)+=us*156;
    if(m.commands==3 && m.startDelay && !--m.startDelay) GPU(0x34)=m.active;
    if(m.commands==3 && m.fall && !--m.fall) GPU(0x34)^=1;
    if(m.commands==4 && m.stopDelay) {
        if(!--m.stopDelay) GPU(0x34)=0;
        else if(m.alternate) GPU(0x34)^=1;
    }
    if(m.hold && --m.hold==0) GPU(0x200)=0;
}
#define KernelMode 0
static NTSTATUS KeDelayExecutionThread(int mode, BOOLEAN alertable, LARGE_INTEGER *interval)
{
    assert(mode==KernelMode && !alertable && !m.irql && !m.lock);
    assert(interval->QuadPart==-10000 && m.testWrites>=2 && m.mapped==6);
    if(m.jobWrites){
        ++m.jobSleeps;
        if(m.jobMode==9)return -1;
        if(m.jobMode==10)return STATUS_SUCCESS;
        if(m.jobMode==11)m.now=1;
        else m.now+=10000;
        return STATUS_SUCCESS;
    }
    ++m.sleeps;
    if(m.waitMode==1) return -1;
    if(m.waitMode==2) return STATUS_SUCCESS; /* frozen clock */
    if(m.waitMode==3) m.now=1;
    else m.now+=m.waitMode==4?156250:10000;
    return STATUS_SUCCESS;
}
static void *MmMapIoSpaceEx(PHYSICAL_ADDRESS pa, unsigned bytes, unsigned prot)
{
    assert(m.mapped<6 && pa.QuadPart==(long long)G76Pa[m.mapped]);
    assert(bytes==(m.mapped==3?12288u:4096u));
    assert(prot==(((m.mapped==2||m.mapped==4||m.mapped==5)?PAGE_READWRITE:PAGE_READONLY)|PAGE_NOCACHE));
    if (++m.attempts==m.failMap) return NULL;
    return pages[m.mapped++];
}
static void MmUnmapIoSpace(void *base, unsigned bytes)
{
    assert(m.mapped>0 && base==pages[--m.mapped] && bytes==G76Len[m.mapped]);
}
static unsigned READ_REGISTER_ULONG(PULONG addr)
{
    unsigned n=(unsigned)((unsigned char*)addr-(unsigned char*)pages)/sizeof(ULONG);
    unsigned w=n/3072, o=n%3072*4;
    assert(w<m.mapped && o<G76Len[w] && !(o&3));
    if (w==5) {
        assert(G76JobAllowed(o) && (m.lock==3 || (!m.lock && ((!m.commands && !m.ack) || m.jobWrites==4))));
        if(!m.lock && m.jobWrites==4 && ++m.postReads==m.postJob) return m.value;
        if(m.lock==3) {
            if(++m.jobReads==m.jobFault)return ~0u;
            if(m.jobMode==5 && o==0x824 && !m.jobWrites)return 8;
            if(m.jobMode==12 && o==0x860 && m.jobWrites==1)return 1;
            if(m.jobMode==13 && o==0x924 && m.jobWrites==2)return 8;
            if(m.jobMode==14 && o==0x8e0 && m.jobWrites==3)return 1;
        }
        return *addr;
    }
    if (m.lock==3) {
        if(m.jobMode==4 && w==2 && o==0x34 && m.jobWrites==3)return 0x10;
        if(m.jobMode==15 && w==4 && o==12 && m.jobWrites==3)return 1;
        if(m.jobMode==16 && w==2 && o==0x3c && m.jobWrites==4)return 1;
        if(m.jobMode==17 && w==2 && o==0x34 && m.jobWrites==2)return 0xc;
        return *addr;
    }
    if(w==0) assert(o==0x100 || o==0x104 || o==0x380 || o==0x384);
    if(w==1) assert(o==0 || o==4);
    if(m.lock) ++m.irqReads;
    if(w==2) assert(o==0 || o==0x10 || o==0x14 || o==0x18 || o==0x1c || o==0x20 || o==0x28 || o==0x2c || o==0x34 || o==0x3c ||
        o==0x90 || o==0x94 || ((o&15)<=4 && (o&0x30)<=0x20 &&
        ((o>=0x100 && o<=0x164) || (o>=0x200 && o<=0x264))));
    if(w==3) assert(o==0x140 || o==0x148);
    /* Fail independent proof after a clean diagnostic sample. No address
     * is exported for a nonzero mock root. Detect a rearmed line, pending
     * delivery, or lost/foreign RAW on its very last read before CLEAR. */
    if(m.lock==2 && m.testWrites==3 && m.proofRace){
        static const unsigned off[]={0,0,0,0x3c,0x20,0x28,0x2c,0x428,0x41c,0x400,0x404,0x430,8,12,0,0};
        unsigned i=m.proofRace;
        assert(i>=3 && i<=15);
        if(w==(i<=6?2u:4u) && o==off[i] && ++m.raceReads==((i==12 || i==13)?3u:2u)){
            ++m.raceHit;
            return i==14?0u:i==15?3u:i==11?1u:0x12345678u;
        }
    }
    if(m.lock==2 && m.testWrites==4 && m.postStatus && w==2 && o==0x34) return m.postStatus;
    if(m.lock==2 && m.testWrites==4 && m.postMode && w==4 && o==0x430 && ++m.raceReads==m.postMode) return 1;
    if(m.lock==2 && m.testWrites==1 && w==2 && o==0x34 && m.maskStatus) return m.maskStatus;
    if(m.lock==2 && m.faultField && !m.faultHit && m.testWrites==m.faultPhase){
        static const unsigned field[]={0,0x34,0x3c,0x20,0x28,0x2c,0x428,0x41c,0x430,0x400,0x404};
        if(w==(m.faultField<=5?2u:4u) && o==field[m.faultField]){
            ++m.faultHit;
            return 0x12345678u;
        }
    }
    if(w==4) {
        assert(m.commands==0 || m.commands>=7);
        assert(o==0 || o==8 || o==12 || (o>=0x400 && o<0x600 &&
          (o%64<=20 || o%64==0x28 || o%64==0x1c || o%64==48 || o%64==52)));
        if(m.lock) {
            if((m.testWrites==3 && m.proofFault>=7 && m.proofFault<=11) ||
               (m.testWrites==4 && m.proofFault>=27 && m.proofFault<=31)){
                static const unsigned offsets[]={0x428,0x41c,0x400,0x404,0x430};
                if(o==offsets[m.proofFault%20-7]) return 0x12345678;
            }
            if(m.testWrites==3){
                if(m.proofFault==14 && o==8) return 1;
                if(m.proofFault==15 && o==12) return 1;
                if(m.proofFault==20 && o==0) return 0;
            }
            if(m.testWrites==4){
                if(m.proofFault==21 && o==0) return 2;
                if(m.proofFault==22 && o==8) return 4;
                if(m.proofFault==23 && o==12) return 2;
            }
            if(m.testDelivery==11 && !m.testWrites && o==0) return 2;
            return *addr;
        }
    }
    if(m.lock==2 && w==2 && o==0x34 && (m.testWrites==2 || m.testWrites==3)){
        unsigned ix=m.testWrites-2;
        ++m.statusReads[ix];
        if(ix && m.omitOff && m.statusReads[ix]==1) return 0;
        if(ix && m.transient && m.statusReads[ix]==1) return 0x10;
        if(m.statusSample[ix])return m.statusSample[ix];
    }
    if(m.lock==2 && m.testWrites==3){
        static const unsigned offsets[]={0,0,0x34,0x3c,0x20,0x28,0x2c};
        if(m.proofFault==1 && w==0 && o==0x100) return 0;
        if(m.proofFault>=2 && m.proofFault<=6 && w==2 && o==offsets[m.proofFault]) return 0x100;
    }
    if (w==2) {
        m.lastGpu=o;
        if(o==0x20) ++m.rawReads;
        if(m.reads[2]<215){
            unsigned *row=m.prefix[m.reads[2]];
            row[0]=o;row[1]=m.commands+m.ack;row[2]=*addr;
        }
        if(m.reads[2]<1024){
            m.gpuTrace[m.reads[2]]=o;
            m.writesAtRead[m.reads[2]]=m.commands+m.ack;
        }
    }
    /* Both reads observe the new nonzero value. A bitmap-only test misses this. */
    if(w==4 && !m.lock && m.replaceAttr && m.reads[w]>=m.replaceAttr &&
       o==0x408) *addr=0x202;
    if (++m.reads[w]==m.inject[w]) {
        m.injected=1;
        return m.value;
    }
    if(w==2 && o==0x94){
        ++m.counterReads;
        if(m.torn) return m.counterReads;
        if(m.rollover) return m.counterReads==1?0:1;
    }
    return *addr;
}
static void WRITE_REGISTER_ULONG(PULONG addr,ULONG value)
{
    static const unsigned offsets[]={0x190,0x180,0x30,0x30,0x30,0x24,0x1c0,0x24};
    static const unsigned values[]={1,0x770077,5,6,8,0x20000,0x770077,0x600};
    if(m.lock==3) {
        assert(m.mapped==6 && m.testWrites==4 && m.fence && m.sawClear && !MMU(0) && !MMU(8));
        switch(m.jobWrites++){
        case 0:assert(addr==&JOB(8) && value==1 && !JOB(0) && !JOB(8) && !JOB(12));break;
        case 1:if(addr==&JOB(8))assert(value==0 && JOB(8)==1);
               else assert(addr==&JOB(0) && value==1 && JOB(8)==1 && !JOB(0));break;
        case 2:assert(addr==&JOB(8) && value==0 && JOB(8)==1);break;
        case 3:assert(addr==&JOB(4) && value==1 && JOB(0)==1 && !JOB(8) && !JOB(12));
               assert(m.jobMode!=3 && m.jobMode!=4 && m.jobMode!=13 && m.jobMode!=14 && m.jobMode!=15);
               if(m.jobMode!=8)JOB(0)=0;
               return;
        default:assert(0);
        }
        if(m.jobMode==18 && m.jobWrites==1)return;
        if(m.jobMode==19 && m.jobWrites==3)return;
        *addr=value;
        JOB(12)=JOB(0)&JOB(8);
        return;
    }
    if(addr==&MMU(0) || addr==&MMU(4) || addr==&MMU(8)){
        static unsigned const off[4]={8,0,8,4}, val[4]={1,1,0,1};
        assert(m.mapped==6 && m.lock==2 && m.commands>=7 && !GPU(0x34));
        if(addr==&MMU(8) && m.testWrites==1){assert(addr==&MMU(8) && value==0);}
        else assert(m.testWrites<4 && addr==&MMU(off[m.testWrites]) && value==val[m.testWrites]);
        ++m.testWrites;
        if(addr==&MMU(8)) {
            if((m.testDelivery==7 && value) || (m.testDelivery==8 && !value))return;
            MMU(8)=value;
            if(m.testDelivery==12 && value) MMU(0)|=4;
        } else if(addr==&MMU(0)) {
            assert(!MMU(0) && MMU(8)==1);
            MMU(0)|=value;
        } else {
            assert(!m.sawClear++ && value==1);
            assert(!MMU(8) && MMU(0)==1 && !MMU(0x41c) && !MMU(0x428));
            if(m.testDelivery!=9)MMU(0)&=~value;
        }
        MMU(12)=MMU(0)&MMU(8);
        return;
    }
    if(addr==&GPU(0x28)){
        assert(m.mapped==6 && m.lock && m.commands==5 && m.masks<2);
        assert(value==(m.masks?0u:0x20000u));
        if(value) assert(!GPU(0x28) && !GPU(0x2c) && (GPU(0x20)&0x20000));
        else assert(GPU(0x28)==0x20000);
        ++m.masks;
        if((m.delivery==6 && value)||(m.delivery==7 && !value)) return;
        GPU(0x28)=value; GPU(0x2c)=value&GPU(0x20);
        if(!value && m.delivery==8)GPU(0x2c)=0x20000;
        return;
    }
    assert(!m.lock);
    assert(m.mapped==6 && !m.injected && m.commands<8);
    if(addr==&GPU(0x24) && value==0x20000)assert(m.masks==2 && !GPU(0x28) && !GPU(0x2c));
    if (addr==&GPU(0x24) && value==0x100) {
        assert(!m.commands && !m.ack && m.lastGpu==0x20 && m.rawReads==3);
        assert(GPU(0x20)==0x100 && !GPU(0x28) && !GPU(0x2c) && !GPU(0x34) && !GPU(0x3c));
        assert(!GPU(0x140) && !GPU(0x150) && !GPU(0x160));
        m.ack=1;
        m.ackStartsAt=m.reads[2];
        if(!m.sticky) GPU(0x20)&=~value;
        GPU(0x20)|=m.afterReset;
        return;
    }
    if (!m.commands) {
        assert(m.lastGpu==0x20 && !GPU(0x20));
        m.tilerStartsAt=m.reads[2];
    }
    assert(addr==&GPU(offsets[m.commands]) && value==values[m.commands]);
    unsigned cmd=++m.commands;
    if(m.noAck==cmd) return;
    if(cmd==1) {GPU(0x150)=GPU(0x160)=1; if(!m.staticPll) pages[3][0x140/4]|=0x20000000;}
    if(cmd==2) {GPU(0x140)=value;if(m.hold)GPU(0x200)=value;}
    if(cmd==3 && !m.startDelay) GPU(0x34)=m.active;
    if(cmd==4 && !m.stopDelay) GPU(0x34)=0;
    if(cmd==5) GPU(0x20)|=0x20000;
    if(cmd==6) GPU(0x20)&=~value;
    if(cmd==7) GPU(0x140)=0;
    if(!m.noPowerIrq && (cmd==1||cmd==2||cmd==7)) GPU(0x20)=0x600;
    if(cmd==8)GPU(0x20)&=~value;
    if(cmd==m.resetAfterCmd) GPU(0x20)|=0x100;
    if(cmd==m.dirty) GPU(0x3c)=1;
    if(cmd==m.lost)pages[0][0x384/4]=0;
}
static int WdfDeviceOpenRegistryKey(void *dev,int type, int access,void *attr,WDFKEY *key)
{
    assert(dev && type==1 && access==14 && !attr && !m.open);
    if (m.failKey==1) return -5;
    *key=1; ++m.open; return 0;
}
static int WdfRegistryOpenKey(WDFKEY key,UNICODE_STRING *name,int access,void *attr,WDFKEY *out) {
    unsigned slot=!wcscmp(*name,L"MaliMmu2Session")?1:
                  !wcscmp(*name,L"MaliMmu3Session")?2:
                  !wcscmp(*name,L"MaliMmu3Fix1Session")?3:
                  !wcscmp(*name,L"MaliMmu3Fix2Session")?4:
                  !wcscmp(*name,L"MaliMmu3Fix3Session")?5:
                  !wcscmp(*name,L"MaliMmu3Fix4Session")?6:
                  !wcscmp(*name,L"MaliMmu4Session")?7:
                  !wcscmp(*name,L"MaliJob1Session")?8:0;
    assert(key==1 && m.open==1 && slot && access==1 && !attr);
    if(m.failKey==slot+4) return -5;
    if(m.stale!=slot && !(slot==6 && m.fence)) return STATUS_OBJECT_NAME_NOT_FOUND;
    *out=2;++m.open;return 0;
}
static int WdfRegistryCreateKey(WDFKEY key,UNICODE_STRING *name,int access,int option, ULONG *disp,void *attr,WDFKEY *out)
{
    if(!wcscmp(*name,L"MaliMmu3Fix4Session")){
        assert(key==1 && m.open==2 && option==1 && access==1 && !attr && !m.stale && !m.fence);
        if(m.failKey==14)return -5;
        *out=3;*disp=m.failKey==15?2:1;++m.open;++m.fence;return 0;
    }
    assert(key==1 && m.open==1 && !wcscmp(*name,L"MaliMmu6Session") && access==2 && option==1 && !attr);
    if (m.failKey==2) return -5;
    *out=2; *disp=m.volatileExists?2:1; ++m.open; m.volatileExists=1; return 0;
}
static int WdfRegistryAssignValue(WDFKEY key,UNICODE_STRING *name,unsigned type,unsigned size,const void *data)
{
    assert(m.open==2 && !m.mapped && !wcscmp(*name,L"MaliMmu6") && type==3 && size==1944);
    assert((unsigned)key==1+m.writes && key<=2);
    if (m.failKey==(unsigned)key+2) return -5;
    memcpy(&m.report[m.writes++],data,1944); return 0;
}
static void WdfRegistryClose(WDFKEY key){assert(m.open==(unsigned)key); --m.open;}
#include "dma.inc"
typedef struct {
    BOOLEAN PassiveHandling,AutomaticSerialization;
    BOOLEAN (*Isr)(WDFINTERRUPT,ULONG);
    NTSTATUS (*EvtInterruptEnable)(WDFINTERRUPT,WDFDEVICE);
    NTSTATUS (*EvtInterruptDisable)(WDFINTERRUPT,WDFDEVICE);
    Desc *InterruptRaw,*InterruptTranslated;
} WDF_INTERRUPT_CONFIG;
#define WDF_INTERRUPT_CONFIG_INIT(conf,isr,dpc) (*(conf)=(WDF_INTERRUPT_CONFIG){.Isr=(isr)})
static NTSTATUS WdfInterruptCreate(WDFDEVICE d,WDF_INTERRUPT_CONFIG *cfg,void *attrs,WDFINTERRUPT *out) {
    assert(d && cfg->Isr && cfg->EvtInterruptEnable && cfg->EvtInterruptDisable && !attrs);
    assert(!cfg->PassiveHandling && !cfg->AutomaticSerialization && !*out);
    unsigned second=m.create++%3;
    assert(cfg->InterruptRaw->u.Interrupt.Vector==G76Gsi[second] && cfg->InterruptTranslated->u.Interrupt.Vector==76+second);
    if(m.irqFail==1+second) return -27;
    *out=second==2?&jobToken:second?&token:d;
    if(second)mmuDevice=d;
    return 0;
}
#include "callbacks.inc"

static Resources valid(void)
{
    Resources r={.count=8};
    for(unsigned i=0;i<3;i++)
        r.desc[5+i]=(Desc){.Type=2,.ShareDisposition=1,.u.Interrupt={G76Gsi[i],0,0}};
    for(unsigned i=0;i<5;i++){
        Desc *d=&r.desc[i];
        d->Type=3; d->ShareDisposition=i==3?3:1; d->Flags=(i!=2 && i!=4);
        d->u.Memory.Start.QuadPart=G76Pa[i]; d->u.Memory.Length=G76Len[i];
    }
    return r;
}
static Resources translated(void)
{
    Resources b=valid();
    for(unsigned i=0;i<3;++i){
        b.desc[5+i].u.Interrupt.Vector=76+i;
        b.desc[5+i].u.Interrupt.Level=6;
        b.desc[5+i].u.Interrupt.Affinity=0x7f;
    }
    return b;
}
static unsigned cases;
static MP_DEVICE c;
static void reset(void)
{
    memset(&dm,0,sizeof(dm));
    memset(pool,0xcc,sizeof(pool));
    dm.bus=0x80100000;
    memset(&m,0,sizeof(m));memset(&c,0,sizeof(c));memset(pages,0,sizeof(pages));
    pages[0][0x100/4]=pages[0][0x104/4]=pages[0][0x380/4]=pages[0][0x384/4]=1;
    pages[1][0]=pages[1][1]=0x200000;
    pages[3][0x140/4]=0x80600412;
    pages[3][0x148/4]=0x10000001;
    GPU(0)=0x72110000;GPU(0x100)=0x770077;GPU(0x110)=GPU(0x120)=1;
    GPU(0x10)=0x301;GPU(0x14)=0x2830;GPU(0x18)=0xff;GPU(0x1c)=7;
    m.now=1000;
    m.active=0x40;
}

static void WdfInterruptAcquireLock(void *irq){
    assert(!m.lock && (irq==&c || irq==&token || irq==&jobToken));m.lock=irq==&jobToken?3:irq==&token?2:1;
}
/* Dispatch only on an unlock, never by calling the driver to poll RAW. */
static void WdfInterruptReleaseLock(void *irq){
    if(irq==&jobToken){
        assert(m.lock==3);
        if(c.JobFlight && m.jobMode!=1 && m.jobMode!=9 && m.jobMode!=10 && m.jobMode!=11 && ++m.jobAttempts>m.jobDelay){
            unsigned reads=m.jobReads;
            assert(!MpJobIsr(&c,2) && !MpJobIsr(&token,2) && reads==m.jobReads);
            assert(MpJobDisable(&token,&c)==STATUS_INVALID_DEVICE_STATE && c.JobFlight);
            if(m.jobMode==3)JOB(0)|=2;
            if(m.jobMode==6)m.now+=5000000;
            if(m.jobMode==7)assert(!MpJobDisable(irq,&c));
            else {
                int served=MpJobIsr(irq,m.jobMode==2?0:2);
                assert(served==(int)c.Last.Job.Claimed);
            }
            reads=m.jobReads;
            assert(!MpJobIsr(irq,2) && m.jobReads==reads && !c.JobFlight);
        }
        m.lock=0;return;
    }
    if(irq==&token){
        assert(m.lock==2);
        if(c.MmuFlight && m.rejectOnly && !m.testAttempts++) {
            unsigned reads=m.irqReads;
            assert(!MpMmuIsr(irq,7) && m.irqReads==reads);
        }
        if(c.MmuFlight && m.testDelivery!=1 && ++m.testAttempts>m.testDelay){
            unsigned reads=m.irqReads, entries=c.Last.Trace.Entries;
            assert(!MpMmuIsr(&c,1) && m.irqReads==reads && c.Last.Trace.Entries==entries);
            assert(MpMmuDisable(&c,&c)==STATUS_INVALID_DEVICE_STATE && c.MmuFlight && c.MmuOnline);
            switch(m.testDelivery){
            case 2:MMU(12)=0;break;
            case 3:MMU(0)|=2;break;
            case 4:MMU(0x41c)=1;break;
            case 5:MMU(8)=3;break;
            case 6:assert(!MpMmuDisable(irq,&c));m.lock=0;return;
            case 10:pages[1][0]=0;break;
            case 13:MMU(0x428)=1;break;
            case 14:assert(!MpMmuIsr(irq,0) && m.irqReads==reads);break;
            case 15:m.now+=5000001;break;
            case 16:m.now=1;break;
            case 17:MMU(0x400)=0x80000000;break;
            case 18:MMU(0x430)=6;break;
            case 19:m.now+=5000000;break;
            case 20:m.now+=0x100000000ull;break;
            }
            /* Deliver at +8.7 us on the waiter's unlock. The passive
             * caller has sampled "not done" and still accounts one wait. */
            if(m.timedPhoto)m.now+=87;
            int served=MpMmuIsr(irq,1);
            assert(served==(c.Last.Test.Claimed!=0));
            if(served) assert(c.Last.Test.Drained && !c.Last.Trace.CleanupError);
            if(m.waitMode==5) m.now+=5000001; /* preemption after serviced IRQ */
            unsigned n=m.irqReads;
            assert(!MpMmuIsr(irq,1) && m.irqReads==n);
        }
        m.lock=0;return;
    }
    assert(m.lock && irq==&c);
    if(c.InFlight && m.delivery!=1 && ++m.interrupts>m.delay) {
        unsigned reads=m.irqReads;
        assert(!MpIsr(&token,0) && m.irqReads==reads && !c.Last.Irq.IsrCount);
        assert(MpDisable(&token,&c)==STATUS_INVALID_DEVICE_STATE && c.InFlight && c.Online);
        switch(m.delivery){
        case 2:GPU(0x2c)=0;break;
        case 3:GPU(0x20)|=4;break;
        case 4:GPU(0x3c)=1;break;
        case 5:GPU(0x28)=0x20400;break;
        case 9:assert(!MpDisable(irq,&c)); m.lock=0;return;
        case 10:pages[1][0]=0;break;
        case 11:m.now+=200001;break;
        case 12:m.now=1;break;
        case 13:GPU(0x20)=0;break;
        case 14:assert(!MpIsr(irq,1) && m.irqReads==reads);break;
        }
        int served=MpIsr(irq,0);
        if(m.injected) assert(!served && c.Last.Irq.Error==IRQ_GUARD);
        else assert(served==(m.delivery==0 || m.delivery==11 || m.delivery==12 || m.delivery==14));
        unsigned n=m.irqReads;
        assert(!MpIsr(irq,0) && m.irqReads==n);
    }
    m.lock=0;
}
static void boot(void){
    reset();GPU(0x20)=0x100;pages[3][0x140/4]|=0x20000000;m.active=0x41;
}
static void six(Resources *r){
    assert(r->count==8);
    memmove(r->desc+6,r->desc+5,3*sizeof(Desc));
    r->desc[5]=r->desc[2];
    r->desc[5].u.Memory.Start.QuadPart=0x18501000;
    r->count=9;
}
static unsigned oldLayout;
static void prepare(void){
    Resources a=valid(),b=translated();
    if(!oldLayout){six(&a);six(&b);}
    assert(!MpEvtPrepareHardware(&c,&a,&b));
    assert(MpEvtPrepareHardware(&c,&a,&b)==STATUS_INVALID_DEVICE_STATE);
    assert(MpEnable(&token,&c)==STATUS_INVALID_DEVICE_STATE && !c.Online);
    assert(MpMmuEnable(&c,&c)==STATUS_INVALID_DEVICE_STATE && !c.MmuOnline);
    assert(c.MmuInterrupt==&token && !MpMmuEnable(&token,&c) && !MpMmuIsr(&token,1));
    assert(MpJobEnable(&token,&c)==STATUS_INVALID_DEVICE_STATE && !c.JobOnline);
    assert(c.JobInterrupt==&jobToken && !MpJobEnable(&jobToken,&c) && !MpJobIsr(&jobToken,2));
    c.Dma=&dm; assert(c.Interrupt==&c);assert(!MpEnable(&c,&c));assert(!MpIsr(&c,0));
}
static void check(int previous,unsigned expected,int commands){
    prepare();
    int rc=MpEvtD0Entry(&c,previous);
    if(!expected){assert(c.Last.Result && c.Last.Result!=16 && m.injected);expected=c.Last.Result;}
    if(c.Last.Result!=expected || (commands>=0 && c.Last.Writes!= (unsigned) commands))
        fprintf(stderr,"case %u result %u expected %u writes %u expected %d IRQ %u phase %u\\n", cases,c.Last.Result,expected,c.Last.Writes,commands,c.Last.Irq.Error,c.Last.FailedAt);
    if(c.Last.Result!=expected){
        const G76MmuTrace *r=&c.Last.Trace;
        fprintf(stderr,"MMU delivery %u writes %u status %x/%x/%x off %x detail %u observed %x fault %u/%u/%u mode %u delay %u frozen %u\n",
            m.testDelivery,m.testWrites,m.maskStatus,m.statusSample[0],m.statusSample[1],r->GpuStatusAfterMaskOff,
            r->Detail,r->Observed,m.proofFault,m.proofRace,m.faultField,m.postMode,m.testDelay,m.freeze);
    }
    assert(c.Last.Result==expected && (rc==0)==(expected==16 || m.stale));
    assert(c.Last.Resources.MemoryCount==(oldLayout?5u:6u) && c.Last.Resources.JobBytes==(oldLayout?0u:4096u));
    assert(c.Last.Resources.JobGsi==320 && c.Last.Resources.Connected==1);
    assert(c.Last.Complete && !c.InFlight && !c.MmuFlight && !c.JobFlight && !m.mapped && !m.lock && !m.open && m.writes==2);
    assert(!memcmp(&m.report[0],&c.Last,1944) && !memcmp(&m.report[1],&c.Last,1944));
    assert(c.Last.Magic==0x36554d4d && c.Last.Size==1944 && c.Last.Driver==0x005a0110);
    assert(c.Last.Writes==m.commands+m.ack+m.masks && (commands<0 || (unsigned)commands==c.Last.Writes));
    assert(m.sawClear==c.Last.Test.Ack);
    assert(c.Last.Proof.LatchedClear==(m.sawClear && c.Last.Trace.GpuStatusAfterMaskOff==0x10));
    if(m.sawClear)assert(!c.Last.Proof.Mask && !c.Last.Proof.Pending && c.Last.Proof.Valid==3 && c.Last.Trace.RawAfter==1);
    assert(!c.Last.Memory.Quarantined);
    assert(c.Last.Trace.SleepCount==m.sleeps && m.sleeps<=504);
    if (!c.Last.Test.Armed) {
        G76MmuTrace empty={0};
        assert(!memcmp(&c.Last.Trace,&empty,sizeof(empty)));
    }
    assert(c.Last.Job.Writes==m.jobWrites && m.jobWrites<=4 && c.Last.Job.Sleeps==m.jobSleeps);
    if(expected==16){
        G76Job *j=&c.Last.Job;
        assert(j->Armed && j->Injected && j->Entries==1 && j->FirstId==2 && j->Claimed);
        assert(j->MaskOff && j->Ack && j->Drained && j->PostChecked && j->Writes==4);
        assert(j->Waits<=512 && j->Elapsed100ns<5000000 && j->StopSource==1 && !j->ClockFlags);
        assert(!j->Error && !j->Detail && !j->Observed && j->ValidMask==31);
        assert(!j->RecheckMask && !j->RecheckPend && j->RecheckRaw==1 && j->ProofValid==7);
        for(unsigned k=0;k<5;k++){
            G76JobPhase *p=&j->Sample[k];
            assert(p->Raw==(k==2 || k==3) && p->Mask==(k==1 || k==2) && p->Pending==(k==2));
            assert(!p->Slot[0] && !p->Slot[1] && !p->Slot[2] && !p->NextBusyMask);
        }
        assert(!JOB(0) && !JOB(8) && !JOB(12) && m.fence==1);
        assert(c.Last.Memory.Result==MP_VERIFIED && dm.deleted && dm.observed==33 && dm.barriers==2);
        assert(c.Last.Memory.IdentityMask==G76_MASK && c.Last.Memory.LowMask==G76_MASK &&
               c.Last.Memory.PostMask==G76_MASK && c.Last.Memory.CheckedPages==G76_MASK &&
               c.Last.Memory.ClearedPages==G76_MASK);

        assert(c.Last.Extra[0].RawGsi==319 && c.Last.Extra[1].RawGsi==320);
        assert(c.Last.Extra[0].Vector==77 && c.Last.Extra[1].Vector==78);
        assert(c.Last.Mmu[0].Valid==511 && c.Last.Mmu[1].Valid==511 && m.reads[4]==588);
        assert(!memcmp(&c.Last.AfterJobAs,&c.Last.As[0],sizeof(G76Inventory)));
        assert(c.Last.AfterJobMmu.Valid==511 && m.postReads==9 && c.Last.Plan.GuardVerified);
        assert(c.Last.Plan.CpuPlan && c.Last.Plan.CpuAttach && c.Last.Plan.CpuWalk &&
            c.Last.Plan.CpuDetach && c.Last.Plan.CpuRestore && c.Last.Plan.Blocked==31 &&
            !c.Last.Plan.OwnerProof && !c.Last.Plan.UnmappedWrites && !c.Last.Plan.RootWrites);
        assert(c.Last.AfterIrqMmu.Valid==511 && c.Last.AfterIrqAs.Empty==255);
        assert(!memcmp(&c.Last.As[0],&c.Last.AfterIrqAs,sizeof(G76Inventory)));
        assert(c.Last.As[0].Empty==255 && c.Last.As[1].Empty==255);
        G76MmuTest *t=&c.Last.Test;
        assert(t->Enabled && t->Armed && t->Injected && t->IsrCount==1 && t->Claimed && t->Raw==1 && t->Mask==1);
        assert(t->Pending==1 && t->Ack && t->Drained && t->MaskOff && t->Waits<=512 && !t->Error && !t->StaleSession);
        const G76MmuTrace *r=&c.Last.Trace;
        assert(r->Valid==127 && r->Entries==1 && !r->Rejected && !r->FirstReject && !r->FirstMessage);
        assert(r->FirstEntryMessage==1 && r->StatusValid==3 && r->GpuStatusAfterMaskOff==m.statusSample[1]);
        assert(r->GpuStatusBeforeMaskOff==m.statusSample[0] && m.statusReads[0]==1 && m.statusReads[1]==2);
        for(unsigned j=0;j<5;j++){
            const G76MmuPhase *p=&c.Last.Samples[j];
            assert(p->Valid==1 && p->Raw==(j==2 || j==3) && p->Pending==(j==2) && p->Mask==(j==1 || j==2));
            assert(p->GpuStatus==(j==1?m.maskStatus:j==2?m.statusSample[0]:j==3?(m.transient?0x10:m.statusSample[1]):0));
            assert(!p->GpuFault && !p->GpuRaw && !p->GpuMask && !p->GpuPending && !p->AsStatus && !p->AsFault && p->AsConfig<=1);
        }
        assert(r->StopSource==STOP_ISR && !r->CleanupError && !r->Detail && !r->Observed);
        assert(!r->MaskAfter && !r->PendAfter && r->RawAfter==1 && !r->FinalRaw && !r->FinalMask && !r->FinalPend);
        assert(r->Limit100ns==5000000 && r->FirstIsr100ns==r->Elapsed100ns && r->Elapsed100ns<=r->Limit100ns);
        assert(!r->DeadlineFlags && t->Waits<=512);
        assert(t->Writes==4 && m.testWrites==4 && !MMU(8) && !MMU(12) && !MMU(0));
        assert(c.Last.Walk.Verified && c.Last.Walk.Leaf && c.Last.Walk.Boundary==3 && c.Last.Walk.Levels==15 && !c.Last.Walk.Mismatch);
        G76Interrupt *p=&c.Last.Irq;
        assert(c.Last.Valid==(m.ack?127u:63u) && c.Last.Held==1 && c.Last.Phase==12);
        assert(c.Last.Actions==((m.ack?0x2000u:0u)|(m.noPowerIrq?0x3dcu:0x7dcu)));
        assert(c.Last.Tick[1].Count-c.Last.Tick[0].Count==780000);
        assert(c.Last.Run.Status==m.active && !c.Last.Post.Status && !c.Last.Post.Shader &&
               c.Last.Post.Tiler==1 && c.Last.Post.L2==1 && !c.Last.Post.Raw);
        assert(p->RawGsi==321 && p->Vector==76 && p->Irql==6 && p->Enabled && p->Arm && p->IsrCount==1 && p->Claimed);
        assert(p->MaskWrites==2 && p->IsrMask==0x20000 && p->IsrPending==0x20000 && p->IsrRaw==(m.noPowerIrq?0x20000:0x20600));
        assert(!p->Error && !p->MaskAfter && !p->PendingAfter && p->AckChecked && p->CapsValid && p->Waits<=512);
    }
    else assert(c.Last.Memory.Result==MP_NOT_RUN && !dm.alloc);
    assert(!MpIsr(&c,0));
    unsigned tries=m.attempts;
    if(c.Online && c.MmuOnline && c.JobOnline) assert(MpEvtD0Entry(&c,4)==rc && m.attempts==tries);
    assert(!MpJobDisable(&jobToken,&c) && !MpJobIsr(&jobToken,2));
    assert(!MpMmuDisable(&token,&c) && !MpMmuIsr(&token,1));
    assert(!MpDisable(&c,&c) && !MpIsr(&c,0) && !MpEvtReleaseHardware(&c,NULL));
    memset(&c,0,sizeof(c));prepare();
    assert(MpEvtD0Entry(&c,5)==STATUS_DEVICE_NOT_READY && m.attempts==tries);
    assert(!m.open && !m.mapped && m.writes==2);
    ++cases;
}
static void save(const char *file){
    FILE *f=fopen(file,"wb");assert(f && fwrite(&m.report[0],1,1944,f)==1944 && !fclose(f));
}
#include "memory-tests.inc"
int main(int argc,char **argv){
    assert(argc==7);cases+=clockTests();
    {
        boot();m.statusSample[0]=0x30;m.statusSample[1]=0x10;m.testDelay=1;
        check(5,G76_MEASURED,11);
        assert(m.report[0].Proof.LatchedClear && !m.report[0].AfterIrqMmu.Raw && !m.mapped);
        boot();m.stale=6;check(5,G76_NOT_INITIAL,0);
        boot();prepare();assert(!MpEvtD0Entry(&c,5));
        assert(!MpMmuDisable(&token,&c) && !MpDisable(&c,&c) && !MpEvtReleaseHardware(&c,NULL));
        Resources a=valid(),b=translated();

        assert(MpEvtPrepareHardware(&c,&a,&b)==STATUS_DEVICE_CONFIGURATION_ERROR);++cases;
    }
    oldLayout=0;
    for(unsigned side=0;side<2;side++)for(unsigned j=0;j<12;j++){
        reset();Resources a=valid(),b=translated();six(&a);six(&b);
        Resources *res=side?&a:&b;
        Desc *d=&res->desc[5];
        switch(j){
        case 0:d->u.Memory.Length=4095;break;
        case 1:d->u.Memory.Length=8192;break;
        case 2:d->u.Memory.Start.QuadPart=0x18502000;break;
        case 3:d->u.Memory.Start.QuadPart=0x18500000;break;
        case 4:d->u.Memory.Start.QuadPart+=0x100000000LL;break;
        case 5:d->u.Memory.Start.QuadPart+=1;break;
        case 6:d->Type=2;break;
        case 7:d->Flags=1;break;
        case 8:d->ShareDisposition=3;break;
        case 9:res->count=10;break;
        case 10:{Desc tmp=*d;*d=res->desc[4];res->desc[4]=tmp;}break;
        default:d->u.Memory.Length=0;break;
        }
        assert(MpEvtPrepareHardware(&c,&a,&b)==STATUS_DEVICE_CONFIGURATION_ERROR);
        assert(!m.attempts && !c.Interrupt && !c.MmuInterrupt && !c.Prepared && !dm.alloc);
        ++cases;
    }
    reset();check(5,16,10); save(argv[1]);
    boot();check(5,16,11);save(argv[2]);
    boot();m.sticky=1;check(5,G76_FAULT,1);save(argv[3]);
    for(unsigned i=0;i<=512;i++){boot();m.delay=i;check(5,16,11);}
    boot();m.delay=513;check(5,G76_TIMEOUT,11);assert(m.report[0].Irq.Error==IRQ_TIMEOUT && m.report[0].Irq.AckChecked);
    boot();m.delivery=1;check(5,G76_TIMEOUT,11);assert(m.report[0].Irq.Error==IRQ_TIMEOUT && m.report[0].Irq.AckChecked && !m.report[0].Irq.Claimed);
    for(unsigned i=2;i<=13;i++){boot();m.delivery=i;check(5,G76_OWNER,-1);assert(m.report[0].Irq.Error && !m.report[0].Irq.AckChecked);}
    boot();m.delivery=14;check(5,16,11);
    for(unsigned bit=0;bit<32;bit++)for(unsigned w=0;w<2;w++){
        reset();if(w)GPU(0x2c)=1u<<bit;else GPU(0x28)=1u<<bit;
        check(5,G76_OWNER,0);
    }
    for(unsigned i=0x10;i<=0x1c;i+=4){reset();GPU(i)=~0u;check(5,G76_INVALID_READ,0);}
    for(unsigned i=0x18;i<=0x1c;i+=4){reset();GPU(i)=0;check(5,G76_MODEL,0);}
    for(unsigned ext=0;ext<2;ext++)
    for(unsigned side=0;side<2;side++)for(unsigned ix=0;ix<3;ix++)for(unsigned j=0;j<10;j++){
        reset();Resources a=valid(),b=translated();
        if(ext){six(&a);six(&b);}
        Desc *d=(side?&b:&a)->desc+5+ext+ix;
        switch(j){
        case 0:d->Flags=1;break;
        case 1:d->ShareDisposition=3;break;
        case 2:d->Type=3;break;
        case 3:d->u.Interrupt.Vector=0;break;
        case 4:if(!side)d->u.Interrupt.Vector=G76Gsi[(ix+1)%3];else d->u.Interrupt.Level=2;break;
        case 5:if(!side)d->u.Interrupt.Vector=G76Gsi[(ix+2)%3];else d->u.Interrupt.Level=16;break;
        case 6:if(!side)d->u.Interrupt.Vector=289;else d->u.Interrupt.Affinity=0;break;
        case 7:(side?&b:&a)->count=4;break;
        case 8:(side?&b:&a)->count=ext?8:9;break;
        case 9:if(!side)d->u.Interrupt.Vector=~0u;else d->u.Interrupt.Vector=76+(ix+1)%3;break;
        }
        assert(MpEvtPrepareHardware(&c,&a,&b)==STATUS_DEVICE_CONFIGURATION_ERROR);++cases;
    }
    reset();m.irqFail=1;
    { Resources a=valid(),b=translated();six(&a);six(&b);assert(MpEvtPrepareHardware(&c,&a,&b)==-27 && !c.Prepared && !c.Interrupt);++cases; }
    reset();m.irqFail=2;
    { Resources a=valid(),b=translated();six(&a);six(&b);assert(MpEvtPrepareHardware(&c,&a,&b)==-27 && !c.Prepared && !c.MmuInterrupt);++cases; }
    reset();m.stale=1;check(5,G76_NOT_INITIAL,0);assert(m.report[0].Test.StaleSession && !m.attempts && !m.testWrites);
    reset();m.stale=2;check(5,G76_NOT_INITIAL,0);assert(m.report[0].Test.StaleSession && !m.attempts && !m.testWrites);
    reset();m.stale=3;check(5,G76_NOT_INITIAL,0);assert(m.report[0].Test.StaleSession && !m.attempts && !m.testWrites);
    reset();m.stale=4;check(5,G76_NOT_INITIAL,0);assert(m.report[0].Test.StaleSession && !m.attempts && !m.testWrites);
    reset();m.stale=6;check(5,G76_NOT_INITIAL,0);assert(m.report[0].Test.StaleSession && !m.attempts && !m.testWrites);
    reset();m.failKey=10;prepare();assert(MpEvtD0Entry(&c,5)==-5 && !m.open && !m.attempts);++cases;
    reset();m.stale=5;check(5,G76_NOT_INITIAL,0);assert(m.report[0].Test.StaleSession && !m.attempts && !m.testWrites);
    reset();m.failKey=9;prepare();assert(MpEvtD0Entry(&c,5)==-5 && !m.open && !m.attempts);++cases;
    reset();m.failKey=8;prepare();assert(MpEvtD0Entry(&c,5)==-5 && !m.open && !m.attempts);++cases;
    reset();m.failKey=7;prepare();assert(MpEvtD0Entry(&c,5)==-5 && !m.open && !m.attempts);++cases;
    reset();m.failKey=6;prepare();assert(MpEvtD0Entry(&c,5)==-5 && !m.open && !m.attempts);++cases;
    reset();m.failKey=5;prepare();assert(MpEvtD0Entry(&c,5)==-5 && !m.open && !m.attempts);++cases;
    for(unsigned i=1;i<=588;i++){
        boot();m.inject[4]=i;m.value=~0u;check(5,G76_INVALID_READ,i>147?11:0);
        unsigned x=(i-1)%147;
        boot();m.inject[4]=i;m.value=1;
        check(5,(x==0 || x==2)?G76_FAULT:G76_OWNER,i>147?11:0);
        assert(m.testWrites==(i>294?4u:0u));
        if(i>294)assert(m.report[0].Test.Drained && m.report[0].Memory.Result==MP_NOT_RUN);
    }
    for(unsigned pass=1;pass<=2;++pass){
        boot();MMU(0x408)=0x101;m.replaceAttr=147*pass;
        check(5,G76_OWNER,11);
        assert((pass==1?m.report[0].As[1].Unstable:m.report[0].AfterIrqAs.Unstable)&1);
        assert(!dm.alloc && m.testWrites==(pass==1?0u:4u));
    }
    for(unsigned i=0;i<8;i++){
        for(unsigned j=0;j<16;j++){
            boot(); MMU(0x430+64*i)=j;
            check(5,j<2?16:G76_OWNER,j<2?11:0);
        }
        for(unsigned j=0;j<6;j++){
            boot();MMU(0x400+64*i+4*j)=0x4000;
            check(5,G76_OWNER,(j==2 || j==3)?11:0);
            if(j==2 || j==3) assert(m.report[0].Plan.AsError==3 && !dm.alloc);
        }
    }
    /* 8 short stalls, then 1 ms yields. A mock unlock dispatches before the next wait. */
    for(unsigned i=0;i<=512;i++){
        boot();m.testDelay=i;check(5,i<=508?G76_MEASURED:G76_TIMEOUT,11);
        if(i>508)assert(m.report[0].Trace.DeadlineFlags==1);
    }
    for(unsigned i=1;i<=20;i++){
        boot();m.testDelivery=i;check(5,i==1?G76_TIMEOUT:(i==19?G76_MEASURED:G76_OWNER),11);
        G76MmuTest *t=&m.report[0].Test;
        G76MmuTrace *r=&m.report[0].Trace;
        if(i==1)assert(t->Error==IRQ_TIMEOUT && t->Waits==508 && t->Drained && !t->Claimed &&
                        r->StopSource==STOP_TIMEOUT && !r->Entries && r->DeadlineFlags==1);
        else if(i!=19)assert(t->Error);
        if(i==14) assert(r->Entries==2 && r->Rejected==1 && r->FirstReject==8 && !r->FirstMessage && !r->FirstEntryMessage && !t->Claimed);
        if(i==15 || i==20)assert(t->Error==IRQ_LATE && r->DeadlineFlags==1 && t->Claimed);
        if(i==20) assert(r->Elapsed100ns==0xffffffffu);
        if(i==16) assert(t->Error==IRQ_CLOCK && r->DeadlineFlags==4);
        if(i==6) assert(r->StopSource==STOP_DISABLE);
        if(i==7 || i==12) assert(r->StopSource==STOP_ARM && !t->Injected);
        if(i==2 || i==3 || i==4 || i==5 || i==7 || i==8 || i==10 || i==11 || i==12 || i==13 || i==17 || i==18)
            assert(!t->Ack);
    }
    /* Same observable .9 timeout + unacknowledged trial, different causes.
     * No address values exported, no clear after loss of proof. */
    for(unsigned i=1;i<=31;i++){
        if((i>11 && i<14) || (i>15 && i<20) || (i>23 && i<27)) continue;
        for(unsigned missing=0;missing<=1;missing++){
            boot();m.testDelivery=missing;m.proofFault=i;check(5,missing?G76_TIMEOUT:G76_OWNER,11);
            G76MmuTest *t=&m.report[0].Test;
            G76MmuTrace *r=&m.report[0].Trace;
            unsigned why=i==14 || i==15 ? IRQ_DRAIN : (i>=21?IRQ_ACK:IRQ_PROOF);
            assert(t->Error==(missing?IRQ_TIMEOUT:why) && r->CleanupError==why && !t->Drained && !t->Claimed);
            assert(r->StopSource==(missing?STOP_TIMEOUT:STOP_ISR) && r->Detail==(i>=27?i-20:i));
            assert(r->Entries==1-missing && r->FirstIsr100ns==0 && t->MaskOff==(why!=IRQ_DRAIN));
            assert(t->Writes==(i>=21?4u:3u) && t->Ack==(i>=21));
            if(i==9||i==10||i==29||i==30)assert(r->Observed==1);
            if(i==20 && missing){
                assert(!r->RawAfter && r->Valid==71 && t->Raw==1 && t->Mask==1 && t->Pending==1);
                save(argv[4]);
            }
        }
    }
    for(unsigned i=1;i<=4;i++){
        boot();m.waitMode=i;m.testDelivery=1;check(5,i==1 || i==3?G76_OWNER:G76_TIMEOUT,11);
        G76MmuTrace *r=&m.report[0].Trace;
        assert(r->DeadlineFlags==(i==1?8u:(i==2?2u:(i==3?4u:1u))));
        if(i==2) assert(m.report[0].Test.Waits==512 && r->SleepCount==504);
    }
    boot();m.testDelivery=1;m.rejectOnly=1;check(5,G76_TIMEOUT,11);
    assert(m.report[0].Trace.Entries==1 && m.report[0].Trace.FirstMessage==7 &&
           m.report[0].Trace.FirstEntryMessage==7 && !m.report[0].Test.IsrCount);
    /* Independent mask-only, injected and persistent status including .11.
     * The additional observation cannot by itself authorize CLEAR. */
    for(unsigned pattern=0;pattern<16;pattern++)for(unsigned missing=0;missing<=1;missing++){
        boot();m.testDelivery=missing;
        m.maskStatus=(pattern&8)?0x20:0;
        m.statusSample[0]=((pattern&1)?0x10:0)|((pattern&4)?0x20:0);
        m.statusSample[1]=(pattern&2)?0x10:0;
        unsigned exact=(pattern==7 && !missing);
        check(5,missing?G76_TIMEOUT:((pattern&2) && !exact)?G76_OWNER:G76_MEASURED,11);
        G76MmuTrace *r=&m.report[0].Trace;
        G76MmuTest *t=&m.report[0].Test;
        assert(r->StatusValid==3 && r->GpuStatusBeforeMaskOff==m.statusSample[0] &&
               r->GpuStatusAfterMaskOff==m.statusSample[1] && m.statusReads[0]==1 && m.statusReads[1]==2);
        assert(r->Entries==1-missing && r->FirstEntryMessage==1-missing && !r->Rejected && t->MaskOff);
        const G76MmuPhase *p=m.report[0].Samples;
        assert(p[0].Valid && p[1].Valid && p[1].GpuStatus==m.maskStatus && !p[1].Raw && p[1].Mask && !p[1].Pending);
        assert(p[2].Valid && p[2].GpuStatus==m.statusSample[0] && p[2].Raw && p[2].Mask && p[2].Pending);
        assert(p[3].Valid && p[3].GpuStatus==m.statusSample[1] && p[3].Raw && !p[3].Mask && !p[3].Pending);
        assert(p[4].Valid==(!(pattern&2) || exact) && m.report[0].Proof.LatchedClear==exact);
        if((pattern&2) && !exact) {
            assert(!(r->Valid&4) && p[3].Raw==1);
            assert(r->Detail==2 && r->Observed==0x10 && r->CleanupError==IRQ_PROOF);
            assert(t->Writes==3 && !t->Claimed && !t->Ack && !t->Drained && MMU(0)==1);
        } else assert(t->Writes==4 && t->Ack && t->Drained);
    }
    boot();m.maskStatus=0x20;m.statusSample[0]=0x30;m.transient=1;check(5,G76_MEASURED,11);
    assert(m.report[0].Samples[3].GpuStatus==0x10 && !m.report[0].Trace.GpuStatusAfterMaskOff);
    boot();m.waitMode=5;check(5,G76_MEASURED,11);
    boot();m.waitMode=4;m.testDelay=14;check(5,G76_MEASURED,11);
    assert(m.report[0].Trace.Elapsed100ns>200000);
    { unsigned allowed=0;
      for(unsigned off=0;off<0x1000;++off) if(G76MmuAllowed(off)) ++allowed;
      assert(allowed==83);++cases;
    }
    /* A one-read foreign bit must veto injection or CLEAR even when
     * subsequent reads are clean. An error after ACK vetoes completion. */
    for(unsigned stage=1;stage<=4;stage++) for(unsigned field=1;field<=10;field++){
        boot();m.faultPhase=stage;m.faultField=field;check(5,G76_OWNER,11);
        const G76Report *s=&m.report[0];
        assert(m.faultHit==1 && !s->Test.Drained && !s->Test.Claimed && !s->Memory.Result);
        assert(s->Test.Writes==(stage==1?2u:stage==4?4u:3u) && s->Test.Ack==(stage==4));
        if(stage==1)assert(!s->Test.Injected && !s->Samples[2].Valid);
        if(stage==2 || stage==3)assert(s->Trace.Detail==19 && s->Samples[stage].Valid);
        if(stage<4 && field>=9)assert(s->Samples[stage].AsConfig==(field==9?16u:32u) + (MMU(0x430)&15));
    }
    /* .12 photo, including the first ID, 8.7 us to the ISR, and one
     * passive wait. Post-CLEAR behavior below is a model, not a capture. */
    boot();m.statusSample[0]=0x30;m.statusSample[1]=0x10;m.timedPhoto=1;m.testDelay=1;
    check(5,G76_MEASURED,11);
    assert(m.report[0].Trace.Elapsed100ns==87 && m.report[0].Test.Waits==1 &&
           m.report[0].Proof.LatchedClear && m.report[0].Samples[4].Valid && m.sawClear==1);
    /* Both the conventional and the FIX4 path must reject every single
     * subsequent fault before a write, even after all phase samples fit. */
    for(unsigned special=0;special<=1;special++)for(unsigned i=3;i<=15;i++){
        if(!special && i==11)continue; /* mode one remains valid on ordinary path */
        boot();m.statusSample[0]=special?0x30:0;m.statusSample[1]=special?0x10:0;
        m.proofRace=i;check(5,G76_OWNER,11);
        const G76Report *s=&m.report[0];
        assert(m.raceHit==1 && !m.sawClear && s->Test.Writes==3 && !s->Memory.Result);
        assert(s->Trace.Detail==(i<12?i:i==12?25u:i==13?26u:20u) && s->Trace.CleanupError==IRQ_PROOF);
        assert(s->Proof.Valid==(i<12?0u:i==12?1u:3u));
        if(i==11)assert(s->Trace.Observed==1);
    }
    /* Reject the same 0x10 during other stop sources, torn transitions,
     * unrelated activity or an invalid first message. Never retry CLEAR. */
    for(unsigned i=1;i<=20;i++){
        if(i==19 || i==9)continue;
        boot();m.testDelivery=i;m.statusSample[0]=0x30;m.statusSample[1]=0x10;
        check(5,i==1?G76_TIMEOUT:G76_OWNER,11);
        assert(!m.sawClear && !m.report[0].Test.Drained && !m.report[0].Memory.Result);
    }
    for(unsigned i=1;i<=3;i++){
        boot();m.testDelivery=1;m.waitMode=i;m.statusSample[0]=0x30;m.statusSample[1]=0x10;
        check(5,i==2?G76_TIMEOUT:G76_OWNER,11);assert(!m.sawClear && m.report[0].Trace.Detail==2);
    }
    boot();m.statusSample[0]=0x30;m.statusSample[1]=0x10;m.omitOff=1;check(5,G76_OWNER,11);
    assert(!m.sawClear && m.report[0].Trace.Detail==2);
    boot();m.statusSample[0]=0x30;m.statusSample[1]=0x10;MMU(0x430)=1;check(5,G76_OWNER,11);
    assert(!m.sawClear && m.report[0].Trace.Detail==2);
    for(unsigned stage=2;stage<=3;stage++)for(unsigned field=2;field<=10;field++){
        boot();m.statusSample[0]=0x30;m.statusSample[1]=0x10;m.faultPhase=stage;m.faultField=field;
        check(5,G76_OWNER,11);assert(m.faultHit && !m.sawClear && m.report[0].Trace.Detail==2);
    }
    for(unsigned i=0;i<7;i++){
        boot();m.statusSample[0]=0x30;m.statusSample[1]=0x10;
        if(i==0)m.postStatus=0x10;
        else if(i==1)m.testDelivery=9; /* latch ignores CLEAR */
        else if(i<=3)m.proofFault=i+20;
        else if(i<=5)m.postMode=i-3;
        else m.postStatus=0x30;
        check(5,G76_OWNER,11);
        const G76Report *s=&m.report[0];
        assert(s->Proof.LatchedClear && m.sawClear==1 && s->Test.Writes==4 &&
               !s->Test.Drained && !s->Test.Claimed && s->Trace.CleanupError==IRQ_ACK && !s->Memory.Result);
        assert(s->Trace.Detail==(i==4?11u:i>=1 && i<=3?i+20u:24u));
        if(i==0)assert(s->Samples[4].Valid && s->Samples[4].GpuStatus==0x10 && !s->Samples[4].Raw);
    }
    boot();m.stall=1;check(5,G76_STALLED,11);
    reset();m.torn=1;check(5,G76_TORN,10);
    reset();m.late=1;check(5,G76_TIMER,10);
    reset();m.noPowerIrq=1;check(5,16,9);
    reset();m.startDelay=2;m.stopDelay=3;check(5,16,10);
    reset();m.active=1;check(5,G76_OWNER,3);
    reset();m.active=0x43;check(5,G76_OWNER,3);
    for(unsigned side=0;side<2;side++)for(unsigned i=0;i<5;i++)for(unsigned bad=0;bad<9;bad++){
        reset(); Resources a=valid(), b=translated(), *r=side?&a:&b;
        six(&a);six(&b);Desc *d=&r->desc[i];
        switch(bad){
        case 0:r->count=3;break;
        case 1:r->count=6;break;
        case 2:d->u.Memory.Start.QuadPart+=0x100000000LL;break;
        case 3:d->u.Memory.Start.QuadPart=G76Pa[(i+1)%5];break;
        case 4:d->u.Memory.Length=4095;break;
        case 5:d->u.Memory.Length=20480;break;
        case 6:d->Type=2;break;
        case 7:d->ShareDisposition=i==3?1:3;break;
        default:d->Flags^=1;break;
        }
        assert(MpEvtPrepareHardware(&c,&a,&b)==STATUS_DEVICE_CONFIGURATION_ERROR);
        assert(MpEvtD0Entry(&c,5)==STATUS_INVALID_DEVICE_STATE && !m.attempts && !m.open);
        ++cases;
    }
    for(unsigned i=1;i<=6;i++){reset();m.failMap=i;check(5,G76_MAP,0);}
    reset();check(5,16,10);
    unsigned pm=m.reads[0],gate=m.reads[1],top=m.reads[3];
    for(unsigned i=1;i<=pm;i++){reset();m.inject[0]=i;m.value=0;check(5,0,-1);}
    for(unsigned i=1;i<=gate;i++){reset();m.inject[1]=i;m.value=0;check(5,0,-1);}
    for(unsigned i=1;i<=top;i++){reset();m.inject[3]=i;m.value=0;check(5,0,-1);}
    for(unsigned i=1;i<=7;i++){
        reset();m.inject[2]=i;m.value=~0u;check(5,G76_INVALID_READ,0);
        reset();m.inject[2]=i;m.value=0x12345678;check(5,G76_MODEL,0);
    }
    unsigned deny[]={0x20,0x28,0x2c,0x34,0x140,0x144,0x150,0x154,0x160,0x164,0x200,0x204,
                     0x210,0x214,0x220,0x224,0x240,0x244,0x250,0x254,0x260,0x264};
    for(unsigned i=0;i<sizeof(deny)/sizeof(*deny);i++){
        reset();GPU(deny[i])=i?1:0x200;check(5,G76_OWNER,0);
    }
    reset();GPU(0x34)=0x40;check(5,G76_OWNER,0);
    reset();GPU(0x20)=0x20000;check(5,G76_FAULT,0);
    reset();GPU(0x20)=1;check(5,G76_FAULT,0);
    for(unsigned i=1;i<=8;i++){
        reset();m.dirty=i;check(5,G76_FAULT,i+(i>=6?2:0));
        reset();m.lost=i;check(5,G76_POWER,i+(i>=6?2:0));
        reset();m.noAck=i;check(5,(i==6||i==8)?G76_POST:G76_TIMEOUT,i+(i>=6?2:0));
    }
    reset();m.noAck=1;m.freeze=1;check(5,G76_TIMEOUT,1);assert(m.report[0].Polls==512);
    for(int i=0;i<=6;i++)if(i!=5){reset();check(i,G76_NOT_INITIAL,0);assert(!m.attempts);}
    for(unsigned i=1;i<=6;i++){reset();m.powerAction=i;check(5,G76_NOT_INITIAL,0);assert(!m.attempts);}
    for(unsigned i=1;i<=4;i++){
        reset();m.failKey=i;prepare();assert(MpEvtD0Entry(&c,5)==-5);
        assert(!m.open && !m.mapped && m.writes==(i==4?1u:0u) && m.attempts==(i<=2?0u:6u));
        assert(MpEvtD0Entry(&c,5)==STATUS_DEVICE_NOT_READY);++cases;
    }
    reset();m.irql=1;prepare();assert(MpEvtD0Entry(&c,5)==STATUS_INVALID_DEVICE_STATE && !m.attempts);++cases;
    reset();m.irqFail=3;
    { Resources a=valid(),b=translated();six(&a);six(&b);assert(MpEvtPrepareHardware(&c,&a,&b)==-27 && !c.Prepared && !c.JobInterrupt);++cases; }
    reset();m.stale=8;check(5,G76_NOT_INITIAL,0);assert(!m.fence && !m.attempts);
    reset();m.stale=7;check(5,G76_NOT_INITIAL,0);assert(!m.fence && !m.attempts);
    for(unsigned i=11;i<=15;i++){
        if(i==13)continue;
        reset();m.failKey=i;prepare();assert(MpEvtD0Entry(&c,5)==(i==15?-2:-5) && !m.open && !m.attempts);++cases;
    }
    for(unsigned i=1;i<=19;i++){
        boot();m.jobMode=i;
        check(5,(i==1||i==10)?G76_TIMEOUT:i==17?G76_MEASURED:G76_OWNER,11);
        G76Job *j=&m.report[0].Job;
        assert(j->Writes<=4 && (i==17 || j->Error));
        if(i==1 || i==7 || i==9 || i==10 || i==11)assert(j->Drained && !j->Claimed);
        if(i==2)assert(j->FirstId==0 && j->Drained && !j->Claimed);
        if(i==4)assert(j->Writes==3 && !j->Ack && j->Observed==0x10);
        if(i==5)assert(!j->Writes && j->Sample[0].Slot[0]==8);
        if(i==6)assert(j->ClockFlags==1 && j->Elapsed100ns==5000000);
        if(i==7)assert(j->StopSource==STOP_DISABLE);
        if(i==8)assert(j->Ack && !j->Drained);
        if(i==10)assert(j->Waits==512 && j->Sleeps==504);
    }
    for(unsigned i=0;i<508;++i){boot();m.jobDelay=i;check(5,16,11);}
    boot();check(5,16,11);unsigned nr=m.jobReads;
    for(unsigned i=1;i<=nr;i++){
        boot();m.jobFault=i;check(5,G76_OWNER,11);assert(!m.report[0].Job.PostChecked);
    }
    for(unsigned i=0;i<4096;i++){
        int allowed=i==0 || i==8 || i==12 || i==0x824 || i==0x860 || i==0x8a4 || i==0x8e0 || i==0x924 || i==0x960;
        assert(G76JobAllowed(i)==allowed);
        if(allowed){boot();JOB(i)=1;check(5,G76_OWNER,0);assert(!m.jobWrites && m.report[0].Job.Detail==5);}
    }
    for(unsigned i=1;i<=9;i++)for(unsigned v=0;v<2;v++){
        boot();m.postJob=i;m.value=v?~0u:1;check(5,v?G76_INVALID_READ:G76_OWNER,11);
        assert(m.report[0].Job.PostChecked && m.report[0].Plan.AsError==2 && !dm.alloc);
        if(i==1 && !v)save(argv[5]);
    }
    for(unsigned bits=0;bits<256;bits++) {
        boot();
        for(unsigned j=0;j<8;j++) MMU(0x430+64*j)=(bits>>j)&1;
        check(5,16,11);
        assert(m.report[0].Plan.LegacyMask==(255u^bits) && m.report[0].Plan.UnmappedMask==bits &&
           m.report[0].Plan.SlotBit==(bits ? bits&(0u-bits) : 1u));
        if(bits==170)save(argv[6]);
    }
    unsigned legal=0, writeChecks=0;
    for(unsigned o=0;o<0x1000;o++) {
        unsigned v[]={0,1,2,3,4,5,6,7,8,0x100,0x101,0x200,0x300,0x400,0x500,0x600,0x601,0x700,0x20000,0x20100,0x20600,0x770077,0xffffffff};
        writeChecks+=sizeof(v)/sizeof(*v);
        for(unsigned j=0;j<sizeof(v)/sizeof(*v);j++) if(G76Permitted(o,v[j])) {
            assert((o==0x190 && v[j]==1) || ((o==0x180 || o==0x1c0) && v[j]==0x770077) ||
                   (o==0x30 && (v[j]==5 || v[j]==6 || v[j]==8)) ||
                   (o==0x24 && (v[j]==0x100 || v[j]==0x200 || v[j]==0x400 || v[j]==0x600 || v[j]==0x20000)));
            ++legal;
        }
    }
    assert(legal==11);
    unsigned count=memoryTests();
    printf("PASS %u scenarios including GPU+MMU+JOB IRQ lock, AS inventory, stale session, timing, retirement, refusal and PnP lifetime, PMU %u gate %u PLL %u, %u write checks, %u memory cases\n",cases,pm,gate,top,writeChecks,count);
}
