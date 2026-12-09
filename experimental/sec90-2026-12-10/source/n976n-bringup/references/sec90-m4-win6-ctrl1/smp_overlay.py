"""Adapt the issued six-GICC .4.16 handoff to physical CPUs 0, 2, 3, 4, 5, 6."""
import hashlib
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent
EDK = HERE.parents[1] / "edk2"
PKG = Path("N976nPlatformPkg")
LIB = PKG / "Library/PlatformBootManagerLib"
INC = PKG / "Include"
ISSUED = EDK / "build-sec90-wifi1-win1-fix15-return-dev1/provenance.json"


def change(source, before, after):
    if source.count(before) != 1:
        raise ValueError(f"Unexpected .4.16 anchor {before!r}")
    return source.replace(before, after)


def overlay_probe(s):
    start = s.index("typedef struct {UINT64 CpuOnTarget,ExpectedAffinity;}")
    end = s.index("typedef struct {UINT64 El,", start)
    s = s[:start] + """/* DT selectors, architectural affinity, and banked GIC IF are independent.
 * Order here is the published ACPI UID minus one, never a DT selector. */
typedef struct {
  UINT64 CpuOnTarget;
  UINT64 ExpectedAffinity;
  UINT32 GicInterface;
  UINT32 MidrValue;
  UINT32 MidrMask;
  BOOLEAN Mt;
} A55_IDENTITY;

STATIC CONST A55_IDENTITY mA55Identity[] = {
  {2,     0x200, 2, 0x4100d050, 0xff00fff0, TRUE},
  {3,     0x300, 3, 0x4100d050, 0xff00fff0, TRUE},
  {4,     0x400, 4, 0x4100d0a0, 0xff00fff0, TRUE},
  {5,     0x500, 5, 0x4100d0a0, 0xff00fff0, TRUE},
  {0x100, 0x100, 6, 0x531f0030, 0xfffffff0, FALSE}
};
STATIC_ASSERT (ARRAY_SIZE(mA55Identity) == ARRAY_SIZE(mN976nA55ProbeReport.Ap),
               "one reserved arena per published AP");
""" + s[end:]
    s = change(s, "if(W->GicInterface>=8 ||", "if(W->GicInterface!=mA55Identity[I].GicInterface || W->GicInterface>=8 ||")
    s = change(s, """(W->Mpidr&BIT24) && ((W->Mpidr^mN976nA55ProbeReport.BspMpidr)&BIT24)==0 &&
    ((W->Midr>>24)&255)==0x41 && ((W->Midr>>4)&4095)==(I<3 ? 0xD05U : 0xD0AU)""",
               """((W->Mpidr&BIT24)!=0)==mA55Identity[I].Mt && W->Midr<=MAX_UINT32 &&
    (W->Midr&mA55Identity[I].MidrMask)==mA55Identity[I].MidrValue""")
    s = change(s, "A.CpuCount<6", "A.CpuCount!=N976N_ACPI_MAX_CPUS || A.BspInterfaceNumber!=0")
    s = change(s, "((C.Midr>>24)&255)!=0x41", "C.Midr>MAX_UINT32 || ((C.Midr>>24)&255)!=0x41")
    s = change(s, "  for(UINTN I=0;I<6;++I)if(A.CpuMpidr[I]!=I)return A55Fail(EFI_ACCESS_DENIED,4);",
               """  /* N976nValidateAcpiAdmission verified every entry, including excluded CPU1
   * and CPU7. Tie the selected entries back to their physical CPU indices. */
  for(UINTN I=0;I<ARRAY_SIZE(mA55Identity);++I)
    if(A.CpuMpidr[I+2]!=mA55Identity[I].CpuOnTarget)return A55Fail(EFI_ACCESS_DENIED,4);""")
    s = change(s, "  mN976nA55ProbeReport.BspInterface=A.BspInterfaceNumber;",
               """  if((MmioRead32(A.GicBase[N976N_ACPI_GICD]+0x800)&0xff)!=1)
    return A55Fail(EFI_COMPROMISED_DATA,9);
  mN976nA55ProbeReport.BspInterface=A.BspInterfaceNumber;""")
    begin = s.index("    UINT64 Now=GetPerformanceCounter();", s.index("STATIC EFI_STATUS A55Wait("))
    end = s.index("    CpuPause();", begin)
    timer = s[begin:end]
    s = s[:begin] + s[end:]
    s = change(s, "    if(W->Parked==N976N_A55_ENTRY_PARKED) {",
               "    UINT64 Parked=W->Parked;\n" + timer + "    if(Parked==N976N_A55_ENTRY_PARKED) {")
    begin = s.index("  if(S!=EFI_BUFFER_TOO_SMALL", s.index("STATIC BOOLEAN A55Owned("))
    end = s.index("  for(UINTN I=0;Ok && I<Bytes;", begin)
    s = s[:begin] + """  EFI_MEMORY_DESCRIPTOR *Map=NULL;
  UINTN Capacity=0;
  for(UINTN Attempt=0;Attempt<3 && S==EFI_BUFFER_TOO_SMALL;++Attempt) {
    if(!Bytes || Bytes<=Capacity || Stride<sizeof(*Map) || (Stride&7) ||
       Stride>(MAX_UINTN-Bytes)/8)return FALSE;
    Capacity=Bytes+8*Stride;
    Map=AllocatePool(Capacity);
    if(!Map)return FALSE;
    Bytes=Capacity;
    S=gBS->GetMemoryMap(&Bytes,Map,&Key,&Stride,&Version);
    if(S==EFI_BUFFER_TOO_SMALL) {
      FreePool(Map);
      Map=NULL;
    }
  }
  if(!Map)return FALSE;
  UINT64 Covered=0;
  BOOLEAN Ok=!EFI_ERROR(S) && Version==EFI_MEMORY_DESCRIPTOR_VERSION &&
    Stride>=sizeof(*Map) && !(Stride&7) && Bytes && Bytes<=Capacity && !(Bytes%Stride);
""" + s[end:]
    s = change(s, "!Map || Stride<sizeof(*Map) ||", "!Map || ((UINTN)Map&7) || Stride<sizeof(*Map) || (Stride&7) ||")
    s = change(s, "!Bytes || Bytes%Stride || mN976nA55ProbeReport.ParkedMask!=31",
               """!Bytes || Bytes%Stride || mN976nA55ProbeReport.Phase!=8 ||
     EFI_ERROR(mN976nA55ProbeReport.Status) || mN976nA55ProbeReport.Reason ||
     mN976nA55ProbeReport.AttemptedMask!=31 || mN976nA55ProbeReport.MapMask!=31 ||
     mN976nA55ProbeReport.GuardMask!=31 || mN976nA55ProbeReport.ParkedMask!=31""")
    return s


def overlay_screen(s):
    s = change(s, "N976N .4.16 | CPU1-5 Windows parking handoff",
               "N976N M4 WIN6 CTRL1 | Windows parking handoff")
    s = change(s, 'L"CPU%u  SMC', 'L"CPU%u UID%u  SMC')
    s = change(s, r'MIDR %Lx\r\n", (UINT32)I+1,',
               r'MIDR %Lx\r\n", (UINT32)I+2, (UINT32)I+1,')
    s = change(s, "    if (I>=3) {", "    if (I>=2) {")
    return change(s, "Screen (66, R->Phase - 2)", "Screen (66, R->Phase - 1)")


def apply(stage):
    """Apply only to the pristine reconstructed release in an owned working tree."""
    release = json.loads(ISSUED.read_text())["sources_sha256"]
    edits = {LIB / "A55Probe.c": overlay_probe, LIB / "PlatformBootManager.c": overlay_screen}
    paths = [*edits, LIB / "AcpiPlatform.c", LIB / "HandoffMemory.c",
             INC / "N976nA55Probe.h", INC / "N976nAcpiPlatform.h"]
    for rel in paths:
        if hashlib.sha256((stage / rel).read_bytes()).hexdigest() != release[str(rel)]:
            raise ValueError(f"Source differs from issued .4.16: {rel}")
    transformed = {rel: transform((stage / rel).read_text()) for rel, transform in edits.items()}
    for rel, source in transformed.items():
        (stage / rel).write_text(source)
