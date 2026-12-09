/* SPDX-License-Identifier: MIT
 * Exercise the actual handoff ACPI snapshot with tables emitted by the BSP test.
 * Readiness and virtual memory ownership have independent mocks in this fixture.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#undef NULL
#include <PiDxe.h>
#include <N976nHandoffMemory.h>
#include <N976nPlatform.h>
#include <N976nAcpiPlatform.h>
#include <N976nBatterySnapshot.h>
#include <N976nTouchLease.h>
#include <N976nBatteryLive.h>
#include <N976nWindowsBoot.h>
#include <N976nUartKd.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include "AcpiBspDsdt.h"

#define N976N_WINDOWS_UART_DEBUG TEST_UART
#define HM_ACPI_COUNT 11
#define HM_ACPI_MAX MAX(sizeof(N976N_BAT_LEASE),MAX(sizeof(N976N_BATTERY_SNAPSHOT),sizeof(mAcpiBspDsdt)))
volatile N976N_ACPI_REPORT mN976nAcpiReport;
volatile N976N_ACPI_PPTT_REPORT mN976nPpttReport;
volatile N976N_BATTERY_SNAPSHOT_REPORT mN976nBatterySnapshotReport;
volatile N976N_UART_DBG2_REPORT mN976nUartDbg2Report;
volatile N976N_WINDOWS_REPORT mN976nWindowsReport;
volatile N976N_HANDOFF_MEMORY_REPORT mN976nHandoffMemoryReport;
static struct {
  UINTN AcpiCount;
  struct { UINT64 Address, Bytes; UINT8 Data[HM_ACPI_MAX]; } Acpi[HM_ACPI_COUNT];
} mHm;
static _Alignas(4096) UINT8 page[HM_ACPI_COUNT][65536];
static UINT32 touched;
static BOOLEAN withheld;
static UINT64 touchPage, batteryPage;
static EFI_STATUS touchStatus, batteryStatus;

UINT64 N976nTouchLeaseAddress(VOID) { return touchPage; }
UINT64 N976nBatteryLiveAddress(VOID) { return batteryPage; }
EFI_STATUS N976nTouchLeaseCheck(VOID) { return touchStatus; }
EFI_STATUS N976nBatteryLiveCheck(VOID) { return batteryStatus; }
BOOLEAN N976nTouchLeaseWithheld(VOID) { return withheld; }
VOID *EFIAPI ZeroMem(VOID *P, UINTN N) { return memset(P,0,N); }
VOID *EFIAPI CopyMem(VOID *P, CONST VOID *Q, UINTN N) { return memcpy(P,Q,N); }
INTN EFIAPI CompareMem(CONST VOID *P, CONST VOID *Q, UINTN N) { return memcmp(P,Q,N); }
UINT8 EFIAPI CalculateSum8(CONST UINT8 *P, UINTN N) { UINT8 sum=0; while(N--) sum+=*P++; return sum; }
static BOOLEAN HmOwned(UINT64 Address, UINT64 Bytes, EFI_MEMORY_TYPE Type, BOOLEAN Runtime)
{
  for (UINTN i=0; i<HM_ACPI_COUNT; i++) if (Address==(UINTN)page[i]) {
    assert (!Runtime && Bytes && Bytes<=sizeof(page[0]));
    assert (Type==((i==8 || i==10) ? EfiACPIMemoryNVS : EfiACPIReclaimMemory));
    if (i==8 || i==10) assert(Bytes==4096);
    touched |= 1U<<i;
    return TRUE;
  }
  return FALSE;
}
static BOOLEAN HmAttributes(UINT64 A, UINT64 N, UINT64 Expected) { return A && N && Expected==EFI_MEMORY_XP; }
static BOOLEAN HmOverlap (UINT64 A, UINT64 N, UINT64 B, UINT64 M) { return A<B+M && B<A+N; }
#include "HmAcpi.inc"

static void reset(BOOLEAN offline)
{
  memset(&mHm,0,sizeof(mHm));
  memset(page,0,sizeof(page));
  touchStatus=batteryStatus=EFI_SUCCESS;
  withheld=offline;
  touchPage=offline ? 0 : (UINTN)page[8];
  touched=0;
  mN976nHandoffMemoryReport.AcpiChecks=0;
  mN976nAcpiReport=(N976N_ACPI_REPORT){.Phase=8,.Checks=0xFF,.OwnershipChecks=0x7F,.AttributeChecks=0x7F,.Madt=(UINTN)page[4],.Gtdt=(UINTN)page[5]};
  mN976nWindowsReport=(N976N_WINDOWS_REPORT){.Rsdp=(UINTN)page[0],.Xsdt=(UINTN)page[1],.Fadt=(UINTN)page[2],.Dsdt=(UINTN)page[3]};
  mN976nPpttReport=(N976N_ACPI_PPTT_REPORT){.Address=(UINTN)page[6],.CoreCount=6,.Bytes=OFFSET_OF(N976N_ACPI_PPTT,Core)+6*sizeof(N976N_ACPI_PPTT_NODE)};
  mN976nBatterySnapshotReport=(N976N_BATTERY_SNAPSHOT_REPORT){.Address=(UINTN)page[7],.Bytes=sizeof(N976N_BATTERY_SNAPSHOT),.OwnershipChecks=1,.AttributeChecks=1,.Published=1};
  N976N_BATTERY_SNAPSHOT *bat=(VOID*)page[7];
  bat->Header.Signature=N976N_BATTERY_SNAPSHOT_SIGNATURE;
  bat->Header.Length=sizeof(*bat); bat->Header.Revision=1;
  memcpy(bat->Header.OemId,"N976N ",6);memcpy(&bat->Header.OemTableId,"BATSNP01",8);
  bat->FormatVersion=N976N_BATTERY_SNAPSHOT_VERSION; bat->Flags=N976N_BATTERY_SNAPSHOT_BOOT_ONLY;
  bat->Header.Checksum=(UINT8)(0-CalculateSum8(page[7],sizeof(*bat)));
  mN976nUartDbg2Report=(N976N_UART_DBG2_REPORT){0};
#if TEST_UART
  mN976nUartDbg2Report=(N976N_UART_DBG2_REPORT){.Address=(UINTN)page[9],.Bytes=sizeof(N976N_UART_DBG2),.Published=1,.OwnershipChecks=1,.AttributeChecks=1};
#endif
  batteryPage=(UINTN)page[10];
}

int main(int argc,char **argv)
{
  assert(argc==2);
  reset(FALSE);
  FILE *f=fopen(argv[1],"rb");
  assert(f && fread(page[4],sizeof(N976N_ACPI_MADT),1,f)==1);
  assert(fread(page[6],sizeof(N976N_ACPI_PPTT),1,f)==1 && fgetc(f)==EOF && !fclose(f));
  memcpy(page[3],mAcpiBspDsdt,sizeof(mAcpiBspDsdt));
  assert(HmAcpi(TRUE) && HmAcpi(FALSE));
  N976N_ACPI_MADT *m=(void*)page[4];
  N976N_ACPI_PPTT *p=(void*)page[6];
  /* Checksums alone cannot identify an altered but internally valid table. */
  m->GiccAp[4].CPUInterfaceNumber=1;
  m->Header.Header.Checksum=0;
  m->Header.Header.Checksum=(UINT8)(0-CalculateSum8(page[4],sizeof(*m)));
  assert(!HmAcpi(FALSE));
  memcpy(page[4],mHm.Acpi[4].Data,sizeof(*m));
  p->Core[5].AcpiProcessorId=1;
  p->Header.Checksum=0;
  p->Header.Checksum=(UINT8)(0-CalculateSum8(page[6],sizeof(*p)));
  assert(!HmAcpi(FALSE));
  memcpy(page[6],mHm.Acpi[6].Data,sizeof(*p));
  assert(HmAcpi(FALSE));
  mN976nPpttReport.CoreCount=5;
  assert(!HmAcpi(FALSE));
  mN976nPpttReport.CoreCount=6;
  mN976nPpttReport.Bytes-=sizeof(p->Core[0]);
  assert(!HmAcpi(FALSE));
  puts("PASS actual HmAcpi: six-GICC/six-leaf tables + generated DSDT capture/recheck, rechecksummed MADT/PPTT changes, wrong count and length");
  return 0;
}
