/* SPDX-License-Identifier: MIT */
#include <N976nGet1.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/FdtLib.h>
#include "RootCompatible.h"

/* All property bytes shown on the console are bounded and printable. */
STATIC BOOLEAN Mismatch (N976N_GET1_GATE *G, CONST CHAR8 *Rule, INT32 Node,
  INT32 Len, UINT32 Index, UINT32 Expected, UINT32 Actual, BOOLEAN HasActual,
  CONST UINT8 *Text)
{
  UINTN I=0;
  for (; Rule[I] && I+1<sizeof(G->Rule); ++I) G->Rule[I]=Rule[I];
  G->Rule[I]=0;
  G->Node=Node; G->Length=Len; G->Index=Index;
  G->Expected=Expected; G->Actual=Actual; G->HasActual=HasActual;
  I=0;
  if (Text && Len>0) {
    for (; I<(UINTN)Len && I+1<sizeof(G->ObservedText); ++I) {
      UINT8 C=Text[I];
      if (C==0 && I+1==(UINTN)Len) break;
      G->ObservedText[I]=C==0?'|':((C>=32 && C<127)?(CHAR8)C:'.');
    }
  }
  G->ObservedText[I]=0;
  return FALSE;
}

STATIC BOOLEAN StringProperty (CONST VOID *Dt, INT32 Node, CONST CHAR8 *Key,
  CONST CHAR8 *Expected, CONST CHAR8 *Rule, N976N_GET1_GATE *G)
{
  INT32 Len;
  CONST UINT8 *V=FdtGetProp(Dt,Node,Key,&Len);
  UINT32 Size=(UINT32)AsciiStrSize(Expected), I=0;
  if (V && Len>=0) {
    while (I<(UINT32)Len && I<Size && V[I]==(UINT8)Expected[I]) ++I;
    if (I==Size && Len==(INT32)Size) return TRUE;
  }
  /* len includes NUL for a DT string. A missing byte has HasActual=0. */
  BOOLEAN Available=V && Len>0 && I<(UINT32)Len;
  return Mismatch(G,Rule,Node,Len,I,I<Size?(UINT8)Expected[I]:0,
                  Available?V[I]:0,Available,V);
}

STATIC BOOLEAN Enabled (CONST VOID *Dt, INT32 Node, CONST CHAR8 *Rule, N976N_GET1_GATE *G)
{
  if (Node<0) return Mismatch(G,Rule,Node,-1,0,0,(UINT32)Node,TRUE,NULL);
  INT32 Len;
  CONST UINT8 *V=FdtGetProp(Dt,Node,"status",&Len);
  if ((!V && Len==-1) || (V && ((Len==5 && !CompareMem(V,"okay",5)) ||
                                  (Len==3 && !CompareMem(V,"ok",3))))) return TRUE;
  return Mismatch(G,Rule,Node,Len,0,0,0,FALSE,V);
}

STATIC BOOLEAN Device (CONST VOID *Dt, CONST CHAR8 *Compat, INT32 *Node,
  CONST CHAR8 *StatusRule, CONST CHAR8 *ParentRule, CONST CHAR8 *DuplicateRule,
  N976N_GET1_GATE *G)
{
  *Node=FdtNodeOffsetByCompatible(Dt,-1,Compat);
  if (!Enabled(Dt,*Node,StatusRule,G)) return FALSE;
  INT32 P=FdtParentOffset(Dt,*Node);
  if (P!=0) return Mismatch(G,ParentRule,*Node,0,0,0,(UINT32)P,TRUE,NULL);
  INT32 Next=FdtNodeOffsetByCompatible(Dt,*Node,Compat);
  return Next==-1 || Mismatch(G,DuplicateRule,*Node,0,0,MAX_UINT32,(UINT32)Next,TRUE,NULL);
}

STATIC BOOLEAN Cells (CONST VOID *Dt, INT32 Node, CONST CHAR8 *Key, CONST UINT32 *Expected,
  UINTN Count, CONST CHAR8 *Rule, N976N_GET1_GATE *G)
{
  INT32 Len;
  CONST UINT8 *V=FdtGetProp(Dt,Node,Key,&Len);
  if (!V || Len!=(INT32)(Count*4))
    return Mismatch(G,Rule,Node,Len,MAX_UINT32,(UINT32)Count*4,(UINT32)Len,V!=NULL,NULL);
  for (UINTN I=0; I<Count; ++I) {
    UINT32 Actual=SwapBytes32(ReadUnaligned32((CONST UINT32 *)(V+I*4)));
    if (Actual!=Expected[I])
      return Mismatch(G,Rule,Node,Len,(UINT32)I,Expected[I],Actual,TRUE,NULL);
  }
  return TRUE;
}

/* Bind the exact CPU policy and the thermal provider used by this experiment. */
STATIC BOOLEAN StepPolicy (CONST VOID *Dt, INT32 Cpu, N976N_GET1_GATE *G)
{
  CONST UINT32 Floors[] = {STEP_TARGET_KHZ,0,1846000,0,1742000,0,1586000,0,1456000,0,1300000,0,
    1157000,0,STEP_START_KHZ,0,949000,0,806000,0,650000,0,546000,0,442000,0};
  INT32 Acpm=FdtPathOffset(Dt,"/acpm"), Tmu=FdtPathOffset(Dt,"/acpm_tmu");
  INT32 Sensor=FdtPathOffset(Dt,"/LITTLE@10090000"), Zone=FdtPathOffset(Dt,"/thermal-zones/LITTLE");
  INT32 Constraints=FdtPathOffset(Dt,"/cpufreq/domain@0/dm-constraints");
  INT32 Mif=FdtPathOffset(Dt,"/cpufreq/domain@0/dm-constraints/mif-perf");
  if (!Enabled(Dt,Sensor,"LITTLE sensor",G) || !Enabled(Dt,Zone,"LITTLE zone",G) ||
      !Enabled(Dt,Tmu,"thermal IPC",G) || !Enabled(Dt,Acpm,"ACPM FVMap",G) ||
      !Enabled(Dt,Constraints,"CPU constraints",G) || !Enabled(Dt,Mif,"MIF constraint",G)) return FALSE;
  UINT32 Ph=FdtGetPhandle(Dt,Sensor);
  if (!Ph || Ph==MAX_UINT32 || FdtFirstSubnode(Dt,Constraints)!=Mif || FdtNextSubnode(Dt,Mif)!=-1)
    return Mismatch(G,"sensor or constraint list",Cpu,0,0,1,0,FALSE,NULL);
  return Cells(Dt,Cpu,"min-freq",(CONST UINT32[]){442000},1,"CPU min",G) &&
    Cells(Dt,Cpu,"dm-type",(CONST UINT32[]){0},1,"CPU DM",G) &&
    Cells(Dt,Mif,"const-type",(CONST UINT32[]){0},1,"MIF minimum",G) &&
    Cells(Dt,Mif,"dm-type",(CONST UINT32[]){3},1,"MIF domain",G) &&
    Cells(Dt,Mif,"table",Floors,ARRAY_SIZE(Floors),"CPU/MIF table",G) &&
    Cells(Dt,Tmu,"acpm-ipc-channel",(CONST UINT32[]){9},1,"thermal channel",G) &&
    Cells(Dt,Zone,"thermal-sensors",&Ph,1,"LITTLE thermal link",G) &&
    Cells(Dt,Sensor,"id",(CONST UINT32[]){2},1,"LITTLE id",G) &&
    Cells(Dt,Sensor,"sensors",(CONST UINT32[]){0x10},1,"LITTLE sensor mask",G) &&
    StringProperty(Dt,Sensor,"tmu_name","LITTLE","LITTLE sensor name",G) &&
    Cells(Dt,Acpm,"fvmap_offset",(CONST UINT32[]){0xa400},1,"FVMap offset",G);
}

BOOLEAN N976nGet1Board (CONST VOID *Dt, UINTN Bytes, N976N_GET1_GATE *G)
{
  G->Bytes=(UINT32)Bytes;
  if (!Dt || Bytes<40 || Bytes>2*1024*1024)
    return Mismatch(G,"DT buffer extent",0,0,0,40,(UINT32)Bytes,Dt!=NULL,NULL);
  INT32 Header=FdtCheckHeader(Dt);
  if (Header!=0) return Mismatch(G,"DT header error",0,0,0,0,(UINT32)Header,TRUE,NULL);
  G->Total=FdtTotalSize(Dt);
  if (G->Total!=Bytes) return Mismatch(G,"DT total bytes",0,0,0,(UINT32)Bytes,G->Total,TRUE,NULL);
  INT32 Len;
  CONST UINT8 *Root=FdtGetProp(Dt,0,"compatible",&Len);
  if (Len<=0 || !N976nRootCompatible(Root,(UINTN)Len))
    return Mismatch(G,"root compatible",0,Len,0,0,0,FALSE,Root);
  /* The marketing model varies by region and PCB revision. Check the cell
   * layout used by the direct children whose register values we decode. The
   * caller has already admitted the phone resources and retired the PMIC. */
  if (!Cells(Dt,0,"#address-cells",(CONST UINT32[]){2},1,"root address cells",G) ||
      !Cells(Dt,0,"#size-cells",(CONST UINT32[]){1},1,"root size cells",G)) return FALSE;
  INT32 Clock, Notify, Ipc;
  if (!Device(Dt,"samsung,exynos9820-clock",&Clock,"clock node/status","clock parent","clock duplicate",G) ||
      !Device(Dt,"samsung,exynos-acpm-dvfs",&Notify,"notify node/status","notify parent","notify duplicate",G) ||
      !Device(Dt,"samsung,exynos-acpm-ipc",&Ipc,"IPC node/status","IPC parent","IPC duplicate",G)) return FALSE;
  INT32 Cpu=FdtPathOffset(Dt,"/cpufreq/domain@0");
  return Enabled(Dt,Cpu,"CPU domain node/status",G) &&
    Enabled(Dt,FdtParentOffset(Dt,Cpu),"CPU parent/status",G) &&
    Cells(Dt,Clock,"reg",(CONST UINT32[]){0,0x1a240000,0x8000},3,"clock reg",G) &&
    Cells(Dt,Clock,"acpm-ipc-channel",(CONST UINT32[]){0},1,"clock channel",G) &&
    Cells(Dt,Notify,"acpm-ipc-channel",(CONST UINT32[]){5},1,"notify channel",G) &&
    Cells(Dt,Ipc,"reg",(CONST UINT32[]){0,N976N_ACPM_MAILBOX,N976N_ACPM_MAILBOX_BYTES,
                                     0,N976N_ACPM_SRAM,N976N_ACPM_SRAM_BYTES},6,"IPC reg",G) &&
    Cells(Dt,Ipc,"initdata-base",(CONST UINT32[]){N976N_ACPM_INIT},1,"IPC init offset",G) &&
    StringProperty(Dt,Cpu,"device_type","cpufreq-domain","CPU device_type",G) &&
    StringProperty(Dt,Cpu,"sibling-cpus","0-3","CPU sibling-cpus",G) &&
    Cells(Dt,Cpu,"cal-id",(CONST UINT32[]){0x0b040002},1,"CPU cal-id",G) &&
    Cells(Dt,Cpu,"max-freq",(CONST UINT32[]){1950000},1,"CPU max-freq",G) && StepPolicy(Dt,Cpu,G);
}
