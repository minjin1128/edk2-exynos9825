/* Actual SEC88 SMP2 C producer with explicit UEFI, PTE, timer and SMC fixtures.
 * This does not execute AArch64 entry instructions or model cache coherency. */
#define N976N_A55_HOST_TEST
#include <PiDxe.h>
#include <N976nA55Probe.h>
#include <N976nAcpiPlatform.h>
#include <Library/N976nBootstrapPolicy.h>
#include <AArch64/AArch64Mmu.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/MemoryAttribute.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#define Need(x) do { if (!(x)) { fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); exit(1); } } while(0)
#define BASE 0x95000000ULL
static unsigned cases;
#define PASS(s) do { ++cases; puts(s); } while(0)
__asm__(".pushsection .rodata\n.balign 8\n.global N976nA55EntryStart\nN976nA55EntryStart:\n.quad 0x1020304050607080,0x90a0b0c0d0e0f001\n.global N976nA55EntryConfig\nN976nA55EntryConfig:\n.zero 56\n.quad 0x1122334455667788\n.global N976nA55EntryEnd\nN976nA55EntryEnd:\n.popsection\n");
EFI_GUID gN976nAcpiAdmissionGuid={3},gEfiMemoryAttributeProtocolGuid={4};
static EFI_BOOT_SERVICES BS; EFI_BOOT_SERVICES *gBS=&BS;
static EFI_DXE_SERVICES DS; EFI_DXE_SERVICES *gDS=&DS;
static EFI_MEMORY_ATTRIBUTE_PROTOCOL Attr;
static struct { EFI_HOB_GUID_TYPE H; N976N_ACPI_ADMISSION A; } Hob;
static UINT64 attrs[40],nextTable,counter,frequency;
static unsigned allocations,smcs,progressCalls,counterReads,mmioReads,cacheWrites,icacheCalls;
static int noHob,validateReject,allocFail,allocOverlap,allocOutside,poolFail,locateFail;
static int reserveMode,mappingMode,corruptPrepare,smcReject,witnessMode,clockMode,postCorrupt;
static int identityMode, configMode, gicMode, mapFault, mapFaultCalls;
static UINT32 bspTarget;
static const UINT64 sel[5]={2,3,4,5,0x100}, aff[5]={0x200,0x300,0x400,0x500,0x100};
static const UINT64 midr[5]={0x411fd050,0x411fd050,0x412fd0a1,0x412fd0a1,0x531f0030};
static UINT64 *pte(UINT64 a);
VOID *EFIAPI ZeroMem(VOID*p,UINTN n){return memset(p,0,n);}
VOID *EFIAPI CopyMem(VOID*p,CONST VOID*q,UINTN n){return memcpy(p,q,n);}
VOID *EFIAPI AllocatePool(UINTN n){return poolFail?NULL:malloc(n);}
VOID EFIAPI FreePool(VOID*p){free(p);}
UINT8 EFIAPI CalculateCheckSum8(CONST UINT8*p,UINTN n){UINT8 s=0;while(n--)s+=*p++;return (UINT8)-s;}
VOID EFIAPI MemoryFence(VOID){}
VOID EFIAPI CpuPause(VOID){}
VOID *EFIAPI GetFirstGuidHob(CONST EFI_GUID*g){Need(g==&gN976nAcpiAdmissionGuid);return noHob?NULL:&Hob;}
BOOLEAN EFIAPI ActualAdmissionValidation(CONST N976N_ACPI_ADMISSION*, UINT64);
BOOLEAN EFIAPI N976nValidateAcpiAdmission(CONST N976N_ACPI_ADMISSION*a,UINT64 p){Need(a&&p==0);return !validateReject&&ActualAdmissionValidation(a,p);}
UINT64 EFIAPI GetPerformanceCounterProperties(UINT64*s,UINT64*e){*s=0;*e=MAX_UINT64;return frequency;}
UINT64 EFIAPI GetPerformanceCounter(VOID){++counterReads;if(clockMode==1)return 0;if(clockMode==2)return counterReads==1?2:1;counter+=1000000;return counter;}
UINT32 EFIAPI MmioRead32(UINTN a){++mmioReads;if(a==0x10101800)return bspTarget;switch(a-N976N_A55_CLOCK_CMU_BASE){case 0x1000:return 0;case 0x1008:return BIT4;case 0x100:case 0x160:return BIT31|BIT29|(150<<16)|(2<<8)|1;default:Need(0);return 0;}}
VOID *EFIAPI WriteBackInvalidateDataCacheRange(VOID*p,UINTN n){Need((UINT64)(UINTN)p>=BASE&&n==0x8000);++cacheWrites;return p;}
VOID *EFIAPI InvalidateInstructionCacheRange(VOID*p,UINTN n){
  Need(n==4096);++icacheCalls;
  if((UINT64)(UINTN)p==BASE+4096){
    if(corruptPrepare==1)((UINT64*)(UINTN)BASE)[3]^=1;
    if(corruptPrepare==2)((UINT8*)p)[0]^=1;
    if(corruptPrepare==3)((UINT64*)p)[2]^=1;
    if(corruptPrepare==4)((UINT64*)(UINTN)(BASE+8192))[0]=1;
    if(configMode==1)((UINT64*)p)[5]=0x100; /* selector must never become affinity */
    if(configMode==2)((UINT64*)p)[4]=1; /* legacy identity is not architectural affinity */
    if(configMode==3)((UINT64*)p)[5]=3; /* selector/affinity pair mismatch */
  }
  return p;
}
static EFI_STATUS EFIAPI alloc(EFI_ALLOCATE_TYPE t,EFI_MEMORY_TYPE m,UINTN n,EFI_PHYSICAL_ADDRESS*a){
 Need(t==AllocateMaxAddress&&m==EfiReservedMemoryType&&n==8&&*a==N976N_BOOTSTRAP_HEAP_END-1);
 ++allocations;if((int)allocations==allocFail)return EFI_OUT_OF_RESOURCES;
 *a=allocOutside?N976N_BOOTSTRAP_HEAP_END:BASE+(allocOverlap?0:allocations-1)*0x8000;return 0;
}
static EFI_STATUS EFIAPI getmap(UINTN*n,EFI_MEMORY_DESCRIPTOR*d,UINTN*k,UINTN*s,UINT32*v){
 if(mapFault==1&&!d){*n=4096;*s=MAX_UINTN/4+1;return EFI_BUFFER_TOO_SMALL;}
 if(mapFault==2&&d&&mapFaultCalls++==0){*n+=sizeof(*d);return EFI_BUFFER_TOO_SMALL;}
 if(mapFault==3&&d){++mapFaultCalls;*n+=sizeof(*d);return EFI_BUFFER_TOO_SMALL;}
 if(mapFault==4&&d){++mapFaultCalls;return EFI_BUFFER_TOO_SMALL;}
 if(mapFault==5&&d){*n+=sizeof(*d);return EFI_SUCCESS;}
 if(mapFault==6&&d){*s=sizeof(*d)+1;return EFI_SUCCESS;}
 *s=sizeof(*d);*k=1;*v=1;UINTN count=reserveMode>=4?2*allocations:allocations;UINTN want=count*sizeof(*d);
 if(!d||*n<want){*n=want;return EFI_BUFFER_TOO_SMALL;} *n=want;
 for(unsigned i=0;i<allocations;i++)d[i]=(EFI_MEMORY_DESCRIPTOR){.Type=reserveMode==1?EfiBootServicesData:EfiReservedMemoryType,.PhysicalStart=BASE+i*0x8000,.NumberOfPages=reserveMode==3?7:8,.Attribute=reserveMode==2?EFI_MEMORY_RUNTIME:0};
 if(reserveMode>=4)for(unsigned i=0;i<allocations;i++){
   d[2*i]=(EFI_MEMORY_DESCRIPTOR){.Type=EfiReservedMemoryType,.PhysicalStart=BASE+i*0x8000+(reserveMode==5?16384:0),.NumberOfPages=4};
   d[2*i+1]=(EFI_MEMORY_DESCRIPTOR){.Type=EfiReservedMemoryType,.PhysicalStart=BASE+i*0x8000,.NumberOfPages=4};
 }
 return 0;
}
static EFI_STATUS EFIAPI setattrs(EFI_PHYSICAL_ADDRESS a,UINT64 n,UINT64 c){
 Need(a>=BASE&&a+n<=BASE+0x28000&&!(n&4095));
 for(UINT64 p=a;p<a+n;p+=4096){
   attrs[(p-BASE)/4096]=c;
   UINT64 e=p|3|TT_AF;
   if(c&EFI_MEMORY_WB)e|=BIT2|TT_SH_INNER_SHAREABLE;
   if(c&EFI_MEMORY_RO)e|=TT_AP_NO_RO;
   if(c&EFI_MEMORY_XP)e|=TT_PXN_MASK|TT_UXN_MASK;
   *pte(p)=e;
 }
 if(a==BASE+4096&&n==4096){
   switch(mappingMode){
     case 1:*pte(a)&=~TT_AP_MASK;break;
     case 2:*pte(BASE)&=~TT_PXN_MASK;break;
     case 3:*pte(BASE)|=BIT2;break;
     case 4:*pte(a)|=TT_PXN_MASK;break;
     case 5:attrs[1]=EFI_MEMORY_WB|EFI_MEMORY_XP;break;
     case 6:*pte(a)|=BIT6;break;
   }
 }
 return 0;
}
static EFI_STATUS EFIAPI getdesc(EFI_PHYSICAL_ADDRESS a,EFI_GCD_MEMORY_SPACE_DESCRIPTOR*d){
 Need(a>=BASE&&a<BASE+0x28000);
 *d=(EFI_GCD_MEMORY_SPACE_DESCRIPTOR){.BaseAddress=a,.Length=4096,.Attributes=attrs[(a-BASE)/4096],.GcdMemoryType=EfiGcdMemoryTypeSystemMemory};return 0;
}
static EFI_STATUS EFIAPI getattrs(EFI_MEMORY_ATTRIBUTE_PROTOCOL*p,EFI_PHYSICAL_ADDRESS a,UINT64 n,UINT64*c){
 Need(p==&Attr&&n==4096&&a>=BASE&&a<BASE+0x28000);
 *c=attrs[(a-BASE)/4096]&(EFI_MEMORY_RO|EFI_MEMORY_XP);if(mappingMode==7&&a==BASE)*c=0;return 0;
}
static EFI_STATUS EFIAPI locate(EFI_GUID*g,VOID*k,VOID**p){Need(g==&gEfiMemoryAttributeProtocolGuid&&!k);*p=&Attr;return locateFail?EFI_NOT_FOUND:0;}
#include "A55Clock.c"
#include "A55Probe.c"
UINT8 EFIAPI CalculateSum8(CONST UINT8 *p,UINTN n){return (UINT8)(0-CalculateCheckSum8(p,n));}
#define N976nValidateAcpiAdmission ActualAdmissionValidation
#include "AcpiPlatform.c"
#undef N976nValidateAcpiAdmission
static A55_CPU cpu;
STATIC VOID A55ReadCpu(A55_CPU*c){*c=cpu;}
VOID EFIAPI ArmMonitorCall(ARM_MONITOR_ARGS*a){
 ++smcs;Need(a->Arg0==0xc4000003&&smcs<=5&&a->Arg1==sel[smcs-1]&&a->Arg1!=1&&a->Arg2==BASE+(smcs-1)*0x8000+4096&&!a->Arg3);
 for(unsigned i=4;i<18;i++)Need(((UINTN*)a)[i]==0);
 Need(allocations==5&&cacheWrites==5&&icacheCalls==5&&progressCalls==smcs);
 N976N_A55_ENTRY_CONFIG *cfg=(VOID*)(UINTN)(a->Arg2+16);
 Need(cfg->Magic==N976N_A55_ENTRY_CONFIG_MAGIC&&cfg->CpuOnTarget==sel[smcs-1]&&cfg->ExpectedAffinity==aff[smcs-1]);
 a->Arg0=0;
 if(postCorrupt==1)((UINT64*)(UINTN)(BASE+0x10000))[0]^=1;
 if(postCorrupt==2)*pte(BASE+0x8000)&=~TT_PXN_MASK;
 if((int)smcs==smcReject){a->Arg0=MAX_UINTN;return;}
 if(clockMode)return;
 N976N_A55_ENTRY_WITNESS*w=(VOID*)(UINTN)(BASE+(smcs-1)*0x8000+8192);
 *w=(N976N_A55_ENTRY_WITNESS){.Magic=N976N_A55_ENTRY_MAGIC,.Version=N976N_A55_ENTRY_VERSION,.Bytes=176,.ExpectedAffinity=aff[smcs-1],.Mpidr=(smcs==5?0x80000000:0x81000000)+aff[smcs-1],.CpuOnTarget=sel[smcs-1],.Midr=midr[smcs-1],.CurrentEl=4,.Daif=0x3c0,.Cntfrq=26000000,.GicInterface=smcs+1,.GicTarget=1ULL<<(smcs+1),.GicCtlr=1,.GicPmr=0xf8,.TimerControl=0,.ReadyDaif=0x3c0,.Parked=N976N_A55_ENTRY_PARKED};
 if(identityMode==14 && smcs==3)w->Midr=0x411fd050;
 if(identityMode==15 && smcs==5)w->Mpidr=0x80000500;
 if(identityMode==16 && smcs==5){w->GicInterface=4;w->GicTarget=16;}
 if(smcs==5){
   if(identityMode==17)w->Mpidr|=BIT24;
   if(identityMode==18)w->Midr^=BIT20;
   if(identityMode==19)w->Midr^=BIT24;
   if(identityMode==20){w->GicInterface=1;w->GicTarget=2;}
   if(identityMode==21)w->Midr|=BIT32;
   if(identityMode==22)w->Midr|=0xF;
 }
 switch(gicMode){case 1:w->GicInterface=0;break;case 2:w->GicTarget=3;break;case 3:w->GicCtlr=0;break;case 4:w->GicPmr=0x80;break;case 5:w->TimerControl=1;break;case 6:w->ReadyDaif=0x2c0;break;case 7:if(smcs==2){w->GicInterface=1;w->GicTarget=2;}break;}
 switch(witnessMode){case 1:w->Midr=0x410fd030;break;case 2:w->Mpidr=0x81000000+aff[smcs-1]+0x100;break;case 3:w->CurrentEl=12;break;case 4:w->Magic^=1;break;case 5:w->Sctlr=BIT2;break;case 6:w->Cntfrq=24000000;break;case 7:w->Reserved1=1;break;case 8:w->Status=1;break;case 9:w->ExpectedAffinity=0;break;case 10:w->CurrentEl=8;break;case 11:w->Bytes=64;break;}
 switch(identityMode){
 case 1:w->Mpidr=smcs;break; /* old generic QEMU MPIDR is not N976N */
 case 2:w->Mpidr&=~BIT24;break;
 case 3:w->Mpidr=0x81000000;break;
 case 4:if(smcs==2)w->Mpidr=0x81000100;break;
 case 5:w->CpuOnTarget=0x100;break;
 case 6:w->CpuOnTarget=smcs;break;
 case 7:w->ExpectedAffinity=smcs;break;
 case 8:w->Mpidr|=1ULL<<32;break;
 case 9:w->Mpidr|=1;break;
 case 10:w->Version=1;break;
 }
 if(postCorrupt==3&&smcs==2)((N976N_A55_ENTRY_WITNESS*)(UINTN)(BASE+8192))->Midr^=1;
}
static UINT64*pte(UINT64 a){UINT64*t=(VOID*)0x92010000;for(int l=1;l<3;l++){UINTN i=(a>>(12+(3-l)*9))&511;if(!t[i]){t[i]=nextTable|3;nextTable+=4096;Need(nextTable<0x92020000);}t=(VOID*)(UINTN)(t[i]&TT_ADDRESS_MASK_DESCRIPTION_TABLE);}return &t[(a>>12)&511];}
static void progress(void){++progressCalls;Need(mN976nA55ProbeReport.Phase==2+progressCalls);}
static EFI_STATUS run(void){return N976nA55Probe(0,progress);}
static void init(void){
 memset((VOID*)0x92010000,0,131072);memset((VOID*)(UINTN)BASE,0,196608);memset(attrs,0,sizeof(attrs));nextTable=0x92011000;
 allocations=smcs=progressCalls=counterReads=mmioReads=cacheWrites=icacheCalls=0;counter=0;frequency=26000000;
 noHob=validateReject=allocFail=allocOverlap=allocOutside=poolFail=locateFail=reserveMode=mappingMode=corruptPrepare=smcReject=witnessMode=clockMode=postCorrupt=0;
 identityMode=configMode=gicMode=mapFault=mapFaultCalls=0;bspTarget=0x01010101;
 mAttempted=FALSE;mProfile=MAX_UINT64;mAttributes=NULL;memset((VOID*)&mN976nA55ProbeReport,0,sizeof(mN976nA55ProbeReport));
 cpu=(A55_CPU){4,5,25,0x92010000,0xff00,0x81000000,0x411fd050};
 memset(&Hob,0,sizeof(Hob));Hob.H.Header.HobLength=sizeof(Hob);Hob.A.CpuCount=8;Hob.A.CounterFrequency=26000000;
 for(int i=0;i<6;i++)Hob.A.CpuMpidr[i]=i;
 Hob.A.Magic=N976N_ACPI_ADMISSION_MAGIC;Hob.A.Version=N976N_ACPI_ABI_VERSION;Hob.A.Size=sizeof(Hob.A);
 Hob.A.Admitted=1;Hob.A.Checks=N976N_ACPI_ADMISSION_CHECKS;Hob.A.GicVersion=EFI_ACPI_6_5_GIC_V2;
 Hob.A.GicMaintenanceGsiv=25;Hob.A.CpuMpidr[6]=0x100;Hob.A.CpuMpidr[7]=0x101;
 const UINT64 bases[]={0x10101000,0x10102000,0x10104000,0x10106000},sizes[]={0x1000,0x1000,0x2000,0x2000},irq[]={29,30,27,26};
 for(unsigned j=0;j<4;++j){Hob.A.GicBase[j]=bases[j];Hob.A.GicBytes[j]=sizes[j];Hob.A.TimerGsiv[j]=irq[j];Hob.A.TimerFlags[j]=EFI_ACPI_6_5_GTDT_TIMER_FLAG_TIMER_INTERRUPT_POLARITY;}
 Hob.A.GicBase[0]=0x10101000;Hob.A.GicBase[1]=0x10102000;
 for(UINT64 a=0x10101000;a<=0x10102000;a+=4096)*pte(a)=a|3|TT_AF|TT_PXN_MASK|TT_UXN_MASK;
 BS.AllocatePages=alloc;BS.GetMemoryMap=getmap;BS.LocateProtocol=locate;DS.SetMemorySpaceAttributes=setattrs;DS.GetMemorySpaceDescriptor=getdesc;Attr.GetMemoryAttributes=getattrs;
 *pte(N976N_A55_CLOCK_CMU_BASE)=N976N_A55_CLOCK_CMU_BASE|3|TT_AF|TT_PXN_MASK|TT_UXN_MASK;
 *pte(N976N_A55_CLOCK_CMU_BASE+4096)=(N976N_A55_CLOCK_CMU_BASE+4096)|3|TT_AF|TT_PXN_MASK|TT_UXN_MASK;
}
int main(int argc,char **argv){
 Need(argc==2);
 Need(mmap((VOID*)0x92010000,131072,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)==(VOID*)0x92010000);
 Need(mmap((VOID*)(UINTN)BASE,196608,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)==(VOID*)(UINTN)BASE);
 init();Need(!run()&&smcs==5&&mN976nA55ProbeReport.ParkedMask==31&&mN976nA55ProbeReport.GuardMask==31&&mN976nA55ProbeReport.MapMask==31&&mN976nA55ProbeReport.Phase==8&&mmioReads==9);PASS("five exact CPU_ON calls / committed APs / retained arenas / clock sample");
 Need(run()==EFI_ALREADY_STARTED&&smcs==5);PASS("duplicate boot probe refused without new CPU_ON");
 init();Need(N976nA55Probe(1,progress)==EFI_UNSUPPORTED&&!smcs&&!allocations&&!mmioReads);PASS("QEMU profile performs no allocation or SMC/MMIO");
 init();Need(N976nA55Probe(2,progress)==EFI_ACCESS_DENIED&&!smcs);PASS("unknown profile rejected");
 init();noHob=1;Need(run()==EFI_ACCESS_DENIED&&!smcs);PASS("missing admission rejected");
 init();Hob.H.Header.HobLength--;Need(run()==EFI_ACCESS_DENIED&&!smcs);PASS("wrong admission size rejected");
 init();validateReject=1;Need(run()==EFI_ACCESS_DENIED&&!smcs);PASS("upstream admission validator refusal propagated");
 init();Hob.A.CpuCount=3;Need(run()==EFI_ACCESS_DENIED&&!smcs);PASS("fewer than four inventory CPUs rejected");
 init();Hob.A.CpuMpidr[2]=0x100;Need(run()==EFI_ACCESS_DENIED&&!smcs);PASS("wrong A55 inventory affinity rejected");
 init();Hob.A.PsciUseHvc=1;Need(run()==EFI_ACCESS_DENIED&&!smcs);PASS("wrong SMC/HVC admission rejected");
 init();cpu.El=8;Need(run()==EFI_ACCESS_DENIED&&!smcs);PASS("BSP wrong EL rejected");
 init();cpu.Mpidr=1;Need(run()==EFI_ACCESS_DENIED&&!smcs);PASS("BSP nonzero affinity rejected");
 init();cpu.Midr=0x410fd030;Need(run()==EFI_ACCESS_DENIED&&!smcs);PASS("BSP non-A55 rejected");
 init();frequency=24000000;Need(run()==EFI_UNSUPPORTED&&!smcs&&!mmioReads);PASS("unexpected timer frequency rejected");
 init();*pte(N976N_A55_CLOCK_CMU_BASE)|=BIT2;Need(run()==EFI_SECURITY_VIOLATION&&!smcs&&!mmioReads);PASS("CMU non-Device mapping refused before MMIO");
 init();*pte(N976N_A55_CLOCK_CMU_BASE)&=~TT_PXN_MASK;Need(run()==EFI_SECURITY_VIOLATION&&!smcs&&!mmioReads);PASS("CMU executable mapping refused before MMIO");
 init();locateFail=1;Need(run()==EFI_NOT_FOUND&&!smcs);PASS("missing memory attribute protocol refused");
 for(int i=1;i<=5;i++){init();allocFail=i;Need(run()==EFI_OUT_OF_RESOURCES&&!smcs&&allocations==(unsigned)i);PASS("allocation failure stops before every CPU_ON");}
 init();allocOverlap=1;Need(run()==EFI_SECURITY_VIOLATION&&!smcs);PASS("overlapping AP arenas refused");
 init();allocOutside=1;Need(run()==EFI_SECURITY_VIOLATION&&!smcs);PASS("out-of-owner arena refused before population");
 init();poolFail=1;Need(run()==EFI_SECURITY_VIOLATION&&!smcs);PASS("memory map allocation failure refused");
 for(int i=1;i<=3;i++){init();reserveMode=i;Need(run()==EFI_SECURITY_VIOLATION&&!smcs);PASS("reserved ownership / no runtime / complete coverage enforced");}
 init();reserveMode=4;Need(run()==EFI_SECURITY_VIOLATION&&!smcs);PASS("duplicate reservation plus equally sized missing coverage rejected");
 init();reserveMode=5;Need(!run()&&smcs==5);PASS("nonoverlapping split reserved descriptors accepted in reverse order");
 for(int i=1;i<=7;i++){init();mappingMode=i;Need(run()==EFI_SECURITY_VIOLATION&&!smcs);PASS("actual PTE and GCD/protocol RO-X / Device-XN mapping enforced");}
 for(int i=1;i<=4;i++){init();corruptPrepare=i;Need(run()==EFI_SECURITY_VIOLATION&&!smcs);PASS("pre-SMC guard / code / config / witness corruption rejected");}
 init();smcReject=2;Need(run()==EFI_DEVICE_ERROR&&smcs==2&&mN976nA55ProbeReport.AttemptedMask==3&&mN976nA55ProbeReport.ParkedMask==1);PASS("CPU_ON rejection retains earlier AP and stops later target");
 for(int i=1;i<=11;i++){init();witnessMode=i;EFI_STATUS s=run();Need(s==EFI_COMPROMISED_DATA&&smcs==1&&!mN976nA55ProbeReport.ParkedMask);PASS("committed witness identity / MIDR / EL / MMU-cache / counter / versioned fields");}
 init();clockMode=3;Need(run()==EFI_TIMEOUT&&smcs==1&&mN976nA55ProbeReport.Ap[0].WaitUs>=500000&&counterReads<100);PASS("actual half-second deadline bounds uncommitted AP");
 init();clockMode=1;Need(run()==EFI_DEVICE_ERROR&&smcs==1&&counterReads==CLOCK_STALL_LIMIT+1);PASS("frozen timer fallback bounded independently");
 init();clockMode=2;Need(run()==EFI_DEVICE_ERROR&&smcs==1&&counterReads==2);PASS("backwards timer rejected");
 init();postCorrupt=1;Need(run()==EFI_SECURITY_VIOLATION&&smcs==1&&mN976nA55ProbeReport.GuardMask==27);PASS("AP corruption of later arena guard stops further CPU_ON");
 init();postCorrupt=2;Need(run()==EFI_SECURITY_VIOLATION&&smcs==1&&mN976nA55ProbeReport.MapMask==29);PASS("AP corruption of later arena permissions stops further CPU_ON");
 init();postCorrupt=3;Need(run()==EFI_SECURITY_VIOLATION&&smcs==2&&mN976nA55ProbeReport.GuardMask==30);PASS("later AP corruption of prior committed witness rejected");
 init();postCorrupt=1;smcReject=1;Need(run()==EFI_SECURITY_VIOLATION&&smcs==1&&mN976nA55ProbeReport.GuardMask==27);PASS("CPU_ON rejection still checks all arena guards");
 init();postCorrupt=2;clockMode=3;Need(run()==EFI_SECURITY_VIOLATION&&smcs==1&&mN976nA55ProbeReport.MapMask==29);PASS("entry timeout still checks all arena permissions");
 for(int i=1;i<=10;i++){init();identityMode=i;Need(run()==EFI_COMPROMISED_DATA&&smcs==(unsigned)(i==4?2:1));Need(mN976nA55ProbeReport.ParkedMask==(unsigned)(i==4?1:0));PASS("selector/affinity namespace, MT, BSP/duplicate/high affinity and version refusal");}
 for(int i=1;i<=3;i++){init();configMode=i;Need(run()==EFI_SECURITY_VIOLATION&&!smcs);PASS("immutable selector/affinity config mutation refused before CPU_ON");}
 init();cpu.Mpidr&=~BIT24;Need(run()==EFI_ACCESS_DENIED&&!smcs&&!mmioReads);PASS("BSP without observed MT topology refused before MMIO/CPU_ON");
 init();Need(!run());Need(mN976nA55ProbeReport.Ap[0].Entry.Mpidr==0x81000200&&mN976nA55ProbeReport.Ap[0].Entry.CpuOnTarget==2);
 for(unsigned j=0;j<5;++j)Need(mN976nA55ProbeReport.Ap[j].WaitUs>0);
 PASS("successful completion time and five AP records retained");
 for(int i=1;i<=7;i++){init();gicMode=i;Need(run()==EFI_COMPROMISED_DATA&&smcs==(unsigned)(i==7?2:1));PASS("banked GIC interface/target/ready state and timer/masks refusal");}
 init();*pte(0x10101000)|=BIT2;Need(run()==EFI_SECURITY_VIOLATION&&!smcs);PASS("GIC mapping must remain Device/XN before AP start");
 init();Need(!run());N976N_ACPI_MADT madt={0};madt.Gicc.CPUInterfaceNumber=0;
 Need(!N976nA55PublishAcpi(0,&madt));
 for(unsigned i=0;i<5;i++){Need(madt.GiccAp[i].MPIDR==aff[i]&&madt.GiccAp[i].CPUInterfaceNumber==i+2&&madt.GiccAp[i].AcpiProcessorUid==i+1&&madt.GiccAp[i].ParkingProtocolVersion==1&&madt.GiccAp[i].ParkedAddress==BASE+i*0x8000+0x4000);}
 PASS("five MADT AP identities/interface numbers/exact disjoint reserved mailboxes");
 EFI_MEMORY_DESCRIPTOR map[8];UINTN bytes=sizeof(map),key,stride;UINT32 version;Need(!getmap(&bytes,map,&key,&stride,&version));
 Need(N976nA55OsMap(map,bytes,stride));PASS("EBS snapshot accepts exact reserved RX code/private witness/Device mailbox arenas");
 map[0].Type=EfiConventionalMemory;Need(!N976nA55OsMap(map,bytes,stride));map[0].Type=EfiReservedMemoryType;PASS("EBS rejects reclaimable AP arena");
 map[0].Attribute|=EFI_MEMORY_RUNTIME;Need(!N976nA55OsMap(map,bytes,stride));map[0].Attribute=0;PASS("EBS rejects runtime overlap in parked arena");
 map[5]=map[0];Need(!N976nA55OsMap(map,bytes+stride,stride));PASS("EBS rejects duplicate AP reservation");
 ((UINT32*)(UINTN)(BASE+0x4000))[0]=0;Need(!N976nA55OsMap(map,bytes,stride));Need(N976nA55PublishAcpi(0,&madt)==EFI_SECURITY_VIOLATION);PASS("mailbox pre-OS mutation blocks publication and EBS");
 init();Need(N976nA55PublishAcpi(0,&madt)==EFI_NOT_READY);PASS("no AP publication before complete entry readiness");
 for(int f=14;f<=21;f++){init();identityMode=f;Need(run()==EFI_COMPROMISED_DATA&&smcs==(unsigned)(f==14?3:5));Need(N976nA55PublishAcpi(0,&madt)==EFI_NOT_READY);PASS("wrong core type, affinity, MT, upper MIDR bits or unexpected GIC IF prevents publication");}
 init();smcReject=5;Need(run()==EFI_DEVICE_ERROR&&smcs==5&&mN976nA55ProbeReport.ParkedMask==15&&mN976nA55ProbeReport.GuardMask==31);PASS("CPU5 refused after CPU4 admitted; retain all guards");
 init();Need(!run());memset(&madt,0,sizeof(madt));
 madt.Header.Header.Signature=EFI_ACPI_6_5_MULTIPLE_APIC_DESCRIPTION_TABLE_SIGNATURE;
 madt.Header.Header.Revision=EFI_ACPI_6_5_MULTIPLE_APIC_DESCRIPTION_TABLE_REVISION;
 madt.Header.Header.Length=sizeof(madt);madt.Gicc.Type=EFI_ACPI_6_5_GIC;
 madt.Gicc.Length=sizeof(madt.Gicc);madt.Gicc.Flags=1;
 N976N_ACPI_PPTT pptt;
 Need(!N976nA55PublishAcpi(0,&madt)&&!N976nBuildAcpiPptt(0,&madt,&pptt)&&pptt.Header.Length==176);
 for(unsigned k=0;k<6;k++)Need(pptt.Core[k].AcpiProcessorId==k&&pptt.Core[k].Flags==(BIT1|BIT3));
 PASS("six PPTT leaves indexed by the same six enabled GICC UIDs");
 madt.GiccAp[4].Flags=0;madt.Header.Header.Checksum=0;madt.Header.Header.Checksum=CalculateCheckSum8((UINT8*)&madt,sizeof(madt));
 Need(N976nBuildAcpiPptt(0,&madt,&pptt)==EFI_COMPROMISED_DATA);PASS("missing last GICC blocks six-leaf PPTT");
 init();identityMode=22;Need(!run());PASS("M4 MIDR permits revision nibble");
 for(unsigned j=0;j<8;++j){init();Hob.A.CpuMpidr[j]^=1;Need(run()==EFI_ACCESS_DENIED&&!smcs);PASS("each of eight DT selectors is mandatory even for an excluded physical CPU");}
 init();Hob.A.BspInterfaceNumber=1;Need(run()==EFI_ACCESS_DENIED&&!smcs&&!mmioReads);PASS("BSP HOB rejects nonzero IF");
 init();bspTarget=2;Need(run()==EFI_COMPROMISED_DATA&&!smcs&&mmioReads==1);PASS("BSP banked GIC target differs from HOB");
 init();mapFault=2;Need(!run()&&mapFaultCalls>=2);PASS("one growing map is retried");
 for(int f=1;f<=6;f++){if(f==2)continue;init();mapFault=f;Need(run()==EFI_SECURITY_VIOLATION&&!smcs);
   if(f==3)Need(mapFaultCalls==3);
   if(f==4)Need(mapFaultCalls==1);
   PASS("overflow, repeated growth, no growth, oversize success, or misaligned stride fail before CPU_ON");}
 init();Need(!run());EFI_ACPI_6_5_GENERIC_TIMER_DESCRIPTION_TABLE gtdt;
 Need(!N976nBuildAcpiTables(&Hob.A,&madt,&gtdt));Need(!N976nA55PublishAcpi(0,&madt));
 Need(!N976nBuildAcpiPptt(0,&madt,&pptt));
 Need(madt.Gicc.AcpiProcessorUid==0&&madt.Gicc.MPIDR==0&&madt.Gicc.CPUInterfaceNumber==0);
 for(unsigned j=0;j<5;++j){Need(madt.GiccAp[j].CPUInterfaceNumber==j+2&&madt.GiccAp[j].MPIDR==aff[j]&&madt.GiccAp[j].Flags==1);
  Need(madt.GiccAp[j].AcpiProcessorUid==j+1&&pptt.Core[j+1].AcpiProcessorId==j+1);}
 FILE *tables=fopen(argv[1],"wb");Need(tables);Need(fwrite(&madt,sizeof(madt),1,tables)==1&&fwrite(&pptt,sizeof(pptt),1,tables)==1&&!fclose(tables));
 PASS("actual admission, MADT/PPTT producers: six GICCs, CPU1 omitted, matching UIDs, exact handoff bytes saved");
 madt.GiccAp[4].MPIDR=madt.GiccAp[0].MPIDR;madt.Header.Header.Checksum=0;madt.Header.Header.Checksum=CalculateCheckSum8((UINT8*)&madt,sizeof(madt));
 Need(N976nBuildAcpiPptt(0,&madt,&pptt)==EFI_COMPROMISED_DATA);PASS("duplicate affinity forbidden by unchanged PPTT gate");
 bytes=sizeof(map);Need(!getmap(&bytes,map,&key,&stride,&version));
 Need(!N976nA55OsMap((void*)((UINT8*)map+1),bytes,stride)&&!N976nA55OsMap(map,bytes,stride+1));
 mN976nA55ProbeReport.MapMask^=1;Need(!N976nA55OsMap(map,bytes,stride));
 PASS("EBS rejects malformed descriptor alignment or incomplete admission masks");
 printf("PASS %u cases\n",cases);return 0;
}
