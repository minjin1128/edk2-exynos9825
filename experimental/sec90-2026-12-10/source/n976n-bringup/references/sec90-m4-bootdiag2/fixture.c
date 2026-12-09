/* Mock services around the complete production BSP. Linux host only. */
#define N976N_DIAG_HOST
#include "BootDiag.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <sys/mman.h>
#define NEED(x) do { if (!(x)) { fprintf(stderr,"assertion failed at %d (%s)\n",__LINE__,#x); exit(2); } } while(0)
#define BASE 0x95000000ULL
#define TABLES 0x92010000ULL
static const char *fault;
static int is(const char *s) { return strcmp(fault,s)==0; }
static UINT64 ticks,attr[41],nextTable,regions[6],counts[6];
static unsigned allocs,smcs,sgis;
static unsigned screenrow,screencol;
static char lines[25][81];
static int frames;
static struct {EFI_HOB_GUID_TYPE H;N976N_ACPI_ADMISSION A;} hob;
static struct {EFI_HOB_GUID_TYPE H;N976N_HIGH_RAM_ADMISSION A;} ram;
EFI_GUID gN976nAcpiAdmissionGuid={1},gEfiMemoryAttributeProtocolGuid={2},gN976nHighRamAdmissionGuid={3};
static EFI_BOOT_SERVICES bs; EFI_BOOT_SERVICES *gBS=&bs;
static EFI_DXE_SERVICES ds; EFI_DXE_SERVICES *gDS=&ds;
static EFI_MEMORY_ATTRIBUTE_PROTOCOL attrs;
static EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL con;
static EFI_SYSTEM_TABLE st; EFI_SYSTEM_TABLE *gST=&st;
static void peer(void);
VOID *EFIAPI ZeroMem(VOID *p,UINTN n){return memset(p,0,n);}
VOID *EFIAPI CopyMem(VOID *p,CONST VOID *q,UINTN n){return memcpy(p,q,n);}
INTN EFIAPI CompareMem(CONST VOID *p,CONST VOID *q,UINTN n){return memcmp(p,q,n);}
VOID *EFIAPI AllocatePool(UINTN n){return malloc(n);}
VOID EFIAPI FreePool(VOID *p){free(p);}
VOID EFIAPI CpuPause(VOID){peer();}
VOID *EFIAPI WriteBackInvalidateDataCacheRange(VOID *p,UINTN n){NEED(p && (n==PAGE || n==8*PAGE));return p;}
VOID *EFIAPI InvalidateInstructionCacheRange(VOID *p,UINTN n){NEED(p && n==PAGE); return p;}
VOID *EFIAPI GetFirstGuidHob(CONST EFI_GUID *g){
  if(g==&gN976nAcpiAdmissionGuid) return is("missing-hob")?NULL:&hob;
  NEED(g==&gN976nHighRamAdmissionGuid);
  return is("high-no-hob")?NULL:&ram;
}
VOID *EFIAPI GetNextGuidHob(CONST EFI_GUID *g,CONST VOID *iter){(void)g;NEED(iter);return NULL;}
BOOLEAN EFIAPI N976nValidateAcpiAdmission(CONST N976N_ACPI_ADMISSION *a,UINT64 p){return a && !p;}
UINT64 EFIAPI GetPerformanceCounterProperties(UINT64 *s,UINT64 *e){*s=0;*e=MAX_UINT64;return 26000000;}
UINT64 EFIAPI GetPerformanceCounter(VOID) {
  if(mCpu[4].Configured && *Field(4,BD_CMD)==1) {
    if(is("clock-regress")) return ticks--;
    if(is("clock-stall")) return ticks;
  }
  ticks+=26000;return ticks;
}
STATIC UINT64 N976nDiagBspPar(UINT64 va) {
  NEED(!mLowPrepared && va==mLowPage && mCpu[4].Isa.Frozen && mCpu[6].Isa.Frozen);
  NEED(!mCpu[4].Configured && !mCpu[6].Configured);
  UINT64 Normal=((255ULL<<56)|va|(3<<7));
  if(is("bsp-par-zero")) return 0;
  if(is("bsp-par-fault")) return 1;
  if(is("bsp-par-pa")) return Normal^PAGE;
  if(is("bsp-par-sh")) return Normal^(1ULL<<7);
  if(is("bsp-par-type")) return Normal^(1ULL<<56);
  return Normal;
}
STATIC VOID ReadRegime(REGIME *r){*r=(REGIME){4,0x1005,25,TABLES,0xff00};}
static UINT64 midr(UINTN p){return p==6?0x531f0030:(p>=4?0x412fd0a1:0x411fd050);}
static UINT64 mpidr(UINTN p){return 0x80000000ULL|(p==6?0:BIT24)|Affinity(p);}
STATIC VOID ReadIds(UINT64 *ids){memset(ids,0,ID_COUNT*8);ids[0]=midr(0);ids[1]=mpidr(0);ids[7]=4ULL<<16;}
STATIC VOID Sync(VOID){}
STATIC VOID Wake(VOID){peer();}
UINT32 EFIAPI MmioRead32(UINTN a){NEED(a==GICD+0x800);return 0x01010101;}
static UINT64 *leaf(UINT64 a) {
  UINT64 *table=(VOID *)(UINTN)TABLES;
  for(int j=1;j<3;++j) {
    UINT64 i=(a>>(12+(3-j)*9))&511;
    if(!table[i]) { table[i]=nextTable|3;nextTable+=PAGE;NEED(nextTable<TABLES+65536); }
    table=(VOID *)(UINTN)(table[i]&TT_ADDRESS_MASK_DESCRIPTION_TABLE);
  }
  return &table[(a>>12)&511];
}
static EFI_STATUS EFIAPI allocate(EFI_ALLOCATE_TYPE t, EFI_MEMORY_TYPE k,UINTN n,EFI_PHYSICAL_ADDRESS *a) {
  NEED(t==AllocateMaxAddress && k==EfiReservedMemoryType && *a==N976N_BOOTSTRAP_HEAP_END-1 && allocs<6);
  if(n==1 && is("low-alloc")) return EFI_OUT_OF_RESOURCES;
  NEED(n==(allocs<5?8:1));
  *a=BASE+allocs*8*PAGE;
  if(allocs==1 && is("overlap")) *a=BASE;
  regions[allocs]=*a;counts[allocs++]=n;return 0;
}
static EFI_STATUS EFIAPI memmap(UINTN *n,EFI_MEMORY_DESCRIPTOR *m,UINTN *key,UINTN *stride,UINT32 *v) {
  *stride=sizeof(*m);*v=EFI_MEMORY_DESCRIPTOR_VERSION;*key=10;
  if(is("stride-overflow")) {*stride=MAX_UINTN/8+1;*n=100;return EFI_BUFFER_TOO_SMALL;}
  if (!m) {*n=allocs*sizeof(*m);return EFI_BUFFER_TOO_SMALL;}
  if(is("growing-map")){*n+=sizeof(*m);return EFI_BUFFER_TOO_SMALL;}
  NEED(*n>=allocs*sizeof(*m));*n=allocs*sizeof(*m);
  for(unsigned i=0;i<allocs;++i)m[i]=(EFI_MEMORY_DESCRIPTOR){
    .PhysicalStart=regions[i],.NumberOfPages=counts[i],.Type=is("ownership")?EfiBootServicesData:EfiReservedMemoryType};
  return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI setattrs(EFI_PHYSICAL_ADDRESS a,UINT64 n,UINT64 bits) {
  NEED(a>=BASE && n && a+n<=BASE+41*PAGE);
  for(UINT64 p=a;p<a+n;p+=PAGE) {
    attr[(p-BASE)/PAGE]=bits;
    UINT64 e=p|3|TT_AF;
    if(bits&EFI_MEMORY_WB)e|=BIT2|TT_SH_INNER_SHAREABLE;
    if(bits&EFI_MEMORY_RO)e|=TT_AP_NO_RO;
    if(bits&EFI_MEMORY_XP)e|=TT_PXN_MASK|TT_UXN_MASK;
    if(is("low-attr") && p==BASE+40*PAGE) e&=~TT_SH_MASK;
    *leaf(p)=e;
  }
  return 0;
}
static EFI_STATUS EFIAPI getdesc(EFI_PHYSICAL_ADDRESS a, EFI_GCD_MEMORY_SPACE_DESCRIPTOR *d) {
  NEED(a>=BASE && a<BASE+41*PAGE);
  *d=(EFI_GCD_MEMORY_SPACE_DESCRIPTOR){.BaseAddress=a,.Length=PAGE,.GcdMemoryType=EfiGcdMemoryTypeSystemMemory,
                                      .Attributes=attr[(a-BASE)/PAGE]};
  return 0;
}
static EFI_STATUS EFIAPI getattrs(EFI_MEMORY_ATTRIBUTE_PROTOCOL *p,EFI_PHYSICAL_ADDRESS a,UINT64 size,UINT64 *v) {
  NEED(p==&attrs && a>=BASE && a<BASE+41*PAGE && size==PAGE);
  *v=attr[(a-BASE)/PAGE]&(EFI_MEMORY_RO|EFI_MEMORY_XP);return 0;
}
static EFI_STATUS EFIAPI locate(EFI_GUID *g,VOID *k,VOID **p){NEED(!k && g==&gEfiMemoryAttributeProtocolGuid);*p=&attrs;return 0;}
VOID EFIAPI ArmMonitorCall(ARM_MONITOR_ARGS *a) {
  UINTN p=mPhysical[smcs++];
  NEED(a->Arg0==0xc4000003 && a->Arg1==Selector(p) && a->Arg2==mCpu[p].Base+PAGE+(Measured(p)?BD_PREFIX:0));
  NEED(allocs==5 && !a->Arg3);
  if(is("smc-fail")){a->Arg0=1;return;}
  a->Arg0=0;
  if(is("park-timeout") && p==6)return;
  N976N_A55_ENTRY_WITNESS *w=(VOID *)Field(p,0);
  *w=(N976N_A55_ENTRY_WITNESS){.Magic=N976N_A55_ENTRY_MAGIC,.Version=N976N_A55_ENTRY_VERSION,
      .Bytes=sizeof(*w),.ExpectedAffinity=Affinity(p),.Mpidr=mpidr(p),.Midr=midr(p),
      .CurrentEl=4,.Cntfrq=26000000,.CpuOnTarget=Selector(p),.GicInterface=p,.GicTarget=1ULL<<p,
      .GicCtlr=1,.GicPmr=0xf0,.ReadyDaif=0x3c0,.Parked=N976N_A55_ENTRY_PARKED};
  if(Measured(p)) {
    *Field(p,BD_IDS)=w->Midr;*Field(p,BD_IDS+8)=w->Mpidr;*Field(p,BD_IDS+8*7)=4ULL<<16;
    if(is("different-features"))
      for(UINTN k=2;k<ID_COUNT;++k)
        if(k!=7)*Field(p,BD_IDS+8*k)=((UINT64)p<<40)|k;
    *Field(p,BD_IDS_DONE)=BD_ID_MARK;
  }
  if(p==6) {
    if(is("bad-midr"))w->Midr^=0x10;
    if(is("bad-mt"))w->Mpidr^=BIT24;
    if(is("bad-if"))w->GicInterface=1;
    if(is("missing-ids"))*Field(p,BD_IDS_DONE)=0;
    if(is("tail-guard"))((volatile UINT8 *)(UINTN)(mCpu[p].Base+PAGE+BD_PREFIX+mExtraSize))[0]^=1;
    if(is("code-corrupt"))((volatile UINT8 *)(UINTN)(mCpu[p].Base+PAGE+BD_PREFIX+mExtraSize-1))[0]^=1;
  }
}
UINT32 EFIAPI MmioWrite32(UINTN a,UINT32 v) {
  UINTN p=sgis++==0?4:6;
  NEED(a==GICD+0xf00 && v==((1U<<(16+p))|5));
  volatile UINT64 *mail=(VOID *)(UINTN)Mail(p);
  NEED(mail[0]==p && mail[1]==mCpu[p].Base+PAGE+BD_ARRIVAL);
  if(is("no-accept") && p==6)return v;
  *Field(p,N976N_A55_W_RESERVED1_OFF)=0x574a;mail[1]=0;
  if(is("no-arrival") && p==6)return v;
  *Field(p,BD_ARR_MIDR)=midr(p);*Field(p,BD_ARR_MPIDR)=mpidr(p);
  *Field(p,BD_ARR_MAIL)=Mail(p)+(is("wrong-mail")&&p==6?PAGE:0);
  *Field(p,BD_ARR_DONE)=BD_ARR_MARK;
  return v;
}
static void peer(void) {
  for(UINTN p=4;p<=6;p+=2) {
    if(!mCpu[p].Arrived)continue;
    if(*Field(p,BD_CMD)==BD_ISA_CMD && !*Field(p,BD_ISA_DONE)) {
      if(is("isa-timeout") && p==4) continue;
      UINT64 off=BD_PREFIX+((UINTN)N976nDiagLdapr-(UINTN)N976nDiagExtraStart);
      BOOLEAN undef=(p==6 && !is("both-load")) || (p==4 && is("control-undef"));
      *Field(p,BD_ISA_STATE)=undef?3:2;
      *Field(p,BD_ISA_ESR)=undef?0x02000000:0;
      *Field(p,BD_ISA_ELR)=off+(is("wrong-pc") && p==6 ? 4 : 0);
      *Field(p,BD_ISA_VALUE)=undef?0:BD_ISA_SENTINEL;
      if(is("isa-bad-value") && p==4) {*Field(p,BD_ISA_STATE)=5;*Field(p,BD_ISA_VALUE)=99;}
      *Field(p,BD_ISA_SAVED_VBAR)=0x2000;*Field(p,BD_ISA_RESTORED_VBAR)=0x2000;
      *Field(p,BD_ISA_SAVED_DAIF)=0x3c0;*Field(p,BD_ISA_RESTORED_DAIF)=0x3c0;
      if(is("vbar-restore") && p==6) *Field(p,BD_ISA_RESTORED_VBAR)=0;
      if(is("daif-restore") && p==4) *Field(p,BD_ISA_RESTORED_DAIF)=0;
      if(is("bad-ec") && p==6) *Field(p,BD_ISA_ESR)=0x96000000;
      if(is("unexpected-sync") && p==6) {
        *Field(p,BD_ISA_STATE)=4;*Field(p,BD_ISA_ESR)=0x96000000;continue;
      }
      *Field(p,BD_ISA_DONE)=BD_ISA_MARK;
    }
    if(!mCpu[p].Configured)continue;
    UINT64 cmd=*Field(p,BD_CMD),ack=*Field(p,BD_ACK);
    NEED(cmd<=2 && !*Field(p,BD_PAGE1) && !*Field(p,BD_PAGE2));
    if(cmd==1 && !ack) {
      NEED(mCpu[4].Isa.Frozen && mCpu[6].Isa.Frozen && mBspParValid);
      if(is("clock-stall") || is("clock-regress") || is("ack1-timeout")) continue;
      *Field(p,BD_SCTLR_BEFORE)=0; *Field(p,BD_REG_STEP)=1;
      if(is("ap-initial") && p==4) {
        *Field(p,BD_SCTLR_BEFORE)=0x02000000;*Field(p,BD_ERROR)=1;continue;
      }
      *Field(p,BD_ACT_ROOT)=*Field(p,BD_TTBR);
      *Field(p,BD_ACT_TCR)=*Field(p,BD_TCR);*Field(p,BD_ACT_MAIR)=*Field(p,BD_MAIR);
      *Field(p,BD_ACT_SCTLR)=0x1005;
      if(is("wrong-root") && p==6)*Field(p,BD_ACT_ROOT)^=PAGE;
      *Field(p,BD_REG_STEP)=2;
      if(is("ap-tcr-mair") && p==4) {
        *Field(p,BD_ACT_TCR)^=16; *Field(p,BD_ACT_MAIR)^=1; *Field(p,BD_ERROR)=1;continue;
      }
      *Field(p,BD_REG_STEP)=3;
      if(is("no-sctlr") && p==4) *Field(p,BD_ACT_SCTLR)=0;
      *Field(p,BD_ACK)=1;
    }
    if(cmd!=2 || *Field(p,BD_FINISHED)==2)continue;
    if(ack==1) {
      if(is("ack2-before-at"))continue;
      *Field(p,BD_AT_STAGE)=1;
      if(is("ack2-at"))continue;
      *Field(p,BD_AT_STAGE)=2;
      if(is("ap-translation")){*Field(p,BD_PAR)=0x80d;*Field(p,BD_ERROR)=2;continue;}
      if(is("ap-zero-par")){*Field(p,BD_PAR)=0;*Field(p,BD_ERROR)=2;continue;}
      *Field(p,BD_PAR)=(255ULL<<56)|mLowPage|(3<<7);
      if(is("non-wb-par"))*Field(p,BD_PAR)^=1ULL<<56;
      *Field(p,BD_ACK)=2;
    }
    UINT64 seq=*Shared(BD_REQ_SEQ);
    if(!seq || seq<=*Shared(BD_RSP_SEQ))continue;
    NEED(*Shared(BD_REQ_DATA)==(seq^BD_REQ_XOR));
    if((is("lost-rsp") || is("bad-req") || is("bad-reqseq") || is("ap-wait")) && p==6 && seq==3){
      if(is("bad-req")){
        *Field(p,BD_ERROR)=4;*Field(p,BD_BAD_ROUND)=seq;*Field(p,BD_BAD_VALUE)=0x1234;
      } else if(is("bad-reqseq") || is("ap-wait")) {
        *Field(p,BD_ERROR)=is("bad-reqseq")?3:5;*Field(p,BD_BAD_ROUND)=seq;
        *Field(p,BD_BAD_VALUE)=is("bad-reqseq")?seq+1:seq-1;
      }
      continue;
    }
    *Shared(BD_RSP_DATA)=(seq^BD_RSP_XOR)^(is("bad-rsp") && p==6 && seq==3);
    *Shared(BD_RSP_SEQ)=seq+(is("early-seq") && p==6 && seq==3);
    if(seq==ROUNDS){
      *Field(p,BD_FINISHED)=2;
      if(is("data-guard"))*Shared(24)^=1;
      if(is("isa-rollback"))*Field(p,BD_ISA_VALUE)^=1;
      if(is("receipt-rollback"))*Field(p,N976N_A55_W_RESERVED1_OFF)=0;
      if(is("jump-reappeared"))((volatile UINT64 *)(UINTN)Mail(p))[1]=mCpu[p].Base+PAGE+BD_ARRIVAL;
      if(is("page-input")) *Field(p,BD_PAGE0)^=PAGE;
    }
  }
}
static void emit(void) {
  if(!frames)return;

  puts("FRAME");
  for(unsigned i=0;i<25 && lines[i][0];++i)puts(lines[i]);
  puts("END FRAME");
}
static EFI_STATUS EFIAPI clear(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *c){(void)c;emit();++frames;memset(lines,0,sizeof(lines));screenrow=screencol=0;return 0;}
static void putchar16(unsigned ch){
  if(ch=='\r'){screencol=0;return;}
  if(ch=='\n'){NEED(++screenrow<25);return;}
  NEED(ch>=32 && ch<=126 && screencol<79 && screenrow<25);
  lines[screenrow][screencol++]=(char)ch;
}
UINTN EFIAPI Print(CONST CHAR16 *fmt, ...) {
  va_list v;va_start(v,fmt);
  while(*fmt){
    if(*fmt!='%'){putchar16(*fmt++);continue;}
    ++fmt;int w=0;while(*fmt>='0' && *fmt<='9'){w=w*10+*fmt++-'0';}
    int l=(*fmt=='L');if(l)++fmt;
    if(*fmt=='s'){
      CONST CHAR16 *s=va_arg(v,CONST CHAR16 *);while(*s)putchar16(*s++);
    }else{
      NEED(*fmt=='u' || *fmt=='x');
      UINT64 b=l?va_arg(v,UINT64):va_arg(v,UINT32);
      char out[40];snprintf(out,sizeof(out),*fmt=='u'?"%0*llu":"%0*llX",w,(unsigned long long)b);
      for(char *c=out;*c;++c)putchar16(*c);
    }
    ++fmt;
  }
  va_end(v);return 1;
}
int main(int argc,char **argv){
  NEED(argc==2);fault=argv[1];
  NEED(mmap((void*)TABLES,65536,3,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0)==(void*)TABLES);
  NEED(mmap((void*)BASE,41*PAGE,3,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0)==(void*)BASE);
  nextTable=TABLES+PAGE;
  bs.AllocatePages=allocate;bs.GetMemoryMap=memmap;bs.LocateProtocol=locate;
  ds.SetMemorySpaceAttributes=setattrs;ds.GetMemorySpaceDescriptor=getdesc;attrs.GetMemoryAttributes=getattrs;
  st.ConOut=&con;con.ClearScreen=clear;
  *leaf(GICD)=GICD|3|TT_AF|TT_PXN_MASK|TT_UXN_MASK;
  *leaf(GICC)=GICC|3|TT_AF|TT_PXN_MASK|TT_UXN_MASK;
  hob.H.Header.HobLength=sizeof(hob);hob.A.CpuCount=8;hob.A.CounterFrequency=26000000;
  hob.A.GicBase[N976N_ACPI_GICD]=GICD;hob.A.GicBase[N976N_ACPI_GICC]=GICC;
  for(unsigned p=0;p<8;p++) hob.A.CpuMpidr[p]=(p<6?p:0x100+p-6);
  if(is("wrong-dt"))hob.A.CpuMpidr[6]=6;
  const UINT64 hb=N976N_HIGH_RAM_BASE;
  ram.H.Header.HobLength=sizeof(ram);ram.A.Magic=N976N_HIGH_RAM_MAGIC;ram.A.Version=N976N_RAM_ADMISSION_VERSION;
  ram.A.Size=sizeof(ram.A);ram.A.Admitted=1;ram.A.Checks=N976N_HIGH_RAM_ADMISSION_ALL;
  ram.A.DynamicMask=7;ram.A.RangeCount=1;ram.A.Base=hb-PAGE;ram.A.Bytes=ram.A.RawBytes=2*PAGE;
  if(is("high-lower-only"))ram.A.Bytes=ram.A.RawBytes=PAGE;
  if(is("high-upper-only")){ram.A.Base=hb;ram.A.Bytes=ram.A.RawBytes=PAGE;}
  if(is("high-invalid"))ram.A.Reason=9;
  ram.A.Ranges[0]=(N976N_RAM_RANGE){ram.A.Base,ram.A.Bytes};
  EFI_STATUS s=Run(is("wrong-profile")?44:0);
  if(mAttributes && !Postcheck()){mPostFailed=TRUE;
    if(!EFI_ERROR(s)){mStage=L"POSTCHECK";s=EFI_SECURITY_VIOLATION;} }
  Show(EFI_ERROR(s)?L"STOP":(mHighSkip?L"PARTIAL":L"PASS"),s);
  emit();
  if(is("good") || is("both-load") || is("different-features") || !strncmp(fault,"high-",5)){
    NEED(s==EFI_SUCCESS && mHighSkip && sgis==2 && smcs==5 && mLow[4].Complete && mLow[6].Complete);
    NEED(mMapMask==ALL_AP && mGuardMask==ALL_AP && mIdMask==0x51);
    NEED(!mCpu[2].Published && !mCpu[3].Published && !mCpu[5].Published && !mCpu[1].Started);
    NEED(mCpu[4].Arrived && mCpu[6].Arrived && mLastCpu==6 && mCpu[6].ArrMpidr==mpidr(6));
    NEED(mCpu[4].Isa.State==2 && mCpu[6].Isa.State==(is("both-load")?2U:3U));
    NEED(mBspParValid && mBspPar!=0);
    if(is("different-features"))
      for(UINTN k=2;k<ID_COUNT;++k)if(k!=7){
        NEED(mCpu[4].Id[k]==((4ULL<<40)|k));
        NEED(mCpu[6].Id[k]==((6ULL<<40)|k));
      }
    if(is("high-no-hob") || is("high-invalid"))NEED(!mInventoryValid && !mDeclared);
    else NEED(mInventoryValid && mDeclared==(is("high-lower-only")?1U:is("high-upper-only")?2U:3U));
  }else{
    NEED(EFI_ERROR(s) && !mHighSkip);
    if(is("isa-timeout") || is("control-undef") || is("isa-bad-value") || is("daif-restore")) {
      NEED(mPreparing==4 && mCpu[6].Isa.Frozen && mCpu[6].Isa.State==3 && !mLowPrepared);
    }
    if(is("unexpected-sync") || is("wrong-pc") || is("bad-ec") || is("vbar-restore"))
      NEED(mPreparing==6 && mCpu[4].Isa.Frozen && !mLowPrepared);
    if(is("isa-rollback")) NEED(mGuardMask!=ALL_AP && mPostFailed);
    const TRANSLATION_OBSERVATION *t=&mCpu[4].Translation;
    if(is("clock-regress") || is("clock-stall") || is("ack1-timeout")) {
      NEED(t->ExpectedAck==1 && !t->ActualAck && !t->ApError && !t->At && !t->Step);
      NEED(t->Source==(is("clock-regress")?BdClockRegress:is("clock-stall")?BdClockStall:BdTimeout));
    }
    if(is("ack2-before-at") || is("ack2-at") || is("ap-translation") || is("ap-zero-par")) {
      NEED(t->ExpectedAck==2 && t->ActualAck==1 && t->Step==3 && !t->Mismatch && mBspParValid);
      if(is("ack2-at") || is("ack2-before-at")) NEED(t->Source==BdTimeout && t->At==(is("ack2-at")?1UL:0UL));
      else NEED(t->Source==BdApError && t->ApError==2 && t->At==2 && t->Par==(is("ap-zero-par")?0UL:0x80dUL));
    }
    if(is("ap-initial") || is("ap-tcr-mair") || is("no-sctlr")) {
      NEED(t->ExpectedAck==1 && t->Mismatch==(is("ap-initial")?16U:is("ap-tcr-mair")?6U:8U));
      NEED(t->Source==(is("no-sctlr")?BdConfiguration:BdApError));
    }
    if(is("wrong-root")) NEED(mCpu[6].Translation.Mismatch==1 && mCpu[6].Translation.Step==3);
    if(!strncmp(fault,"bsp-par-",8)) {
      NEED(mBspParValid && !mLowPrepared && !mCpu[4].Configured && !mCpu[6].Configured);
      NEED(!*Shared(0) && !*Shared(24));
    }
    if(is("low-alloc")||is("low-attr"))NEED(mCpu[4].Arrived && mCpu[6].Arrived && mIdMask==0x51);
    if(is("no-arrival"))NEED(mCpu[6].Accepted==0x574a && !mCpu[6].Arrival && mCpu[4].Arrived);
    if(is("no-accept"))NEED(!mCpu[6].Accepted && !mCpu[6].Arrival && mCpu[4].Arrived);
    if(is("lost-rsp"))NEED(s==EFI_TIMEOUT && mLow[4].Complete && mLow[6].Direction==0 && mLow[6].Want==3 && mLow[6].Got==2);
    if(is("bad-req"))NEED(s==EFI_DEVICE_ERROR && mLow[6].Reason==4 && mLow[6].Direction==1 && mLow[6].Got==0x1234);
    if(is("bad-reqseq") || is("ap-wait"))
      NEED(s==EFI_DEVICE_ERROR && mLow[6].Direction==1 && mLow[6].Want==3 &&
        mLow[6].Got==(is("bad-reqseq")?4ULL:2ULL) && mLow[6].Reason==(is("bad-reqseq")?3ULL:5ULL));
    if(is("bad-rsp") || is("early-seq"))NEED(mLow[6].Direction==2 && mLow[6].Got!=mLow[6].Want);
  }
  NEED(Run(0)==EFI_ALREADY_STARTED);
  printf("OK %s\n",fault);return 0;
}
