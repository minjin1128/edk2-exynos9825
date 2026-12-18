STATIC BOOLEAN
N976nButtonDevicePage (UINTN Address)
{
  UINT64 Par;
  __asm__ volatile ("at s1e1r, %1\n\tisb\n\tmrs %0, par_el1"
                    : "=r"(Par) : "r"(Address) : "memory");
  return !(Par & 1) && (Par >> 56) == 0 && (Par & 0x0000FFFFFFFFF000ULL) == Address;
}

STATIC UINT32
N976nButtonLateReasons (UINT32 Early)
{
  UINT64 El, Sctlr, SavedPar;
  if (Early == N976N_BUTTON_NO_RECORD) return Early;
  UINT32 Gate = Early & (ButtonRouteNoBoard | ButtonRouteNoMapping);
  if (Gate != 0) return Gate;
  __asm__ volatile ("mrs %0, CurrentEL" : "=r"(El));
  if (El != 4) return ButtonRouteNoMapping;
  __asm__ volatile ("mrs %0, sctlr_el1" : "=r"(Sctlr));
  if (!(Sctlr & 1)) return ButtonRouteNoMapping;
  BOOLEAN InterruptState = SaveAndDisableInterrupts ();
  __asm__ volatile ("mrs %0, par_el1" : "=r"(SavedPar));
  BOOLEAN Mapped = N976nButtonDevicePage (0x15850000U) && N976nButtonDevicePage (0x10101000U);
  __asm__ volatile ("msr par_el1, %0\n\tisb" :: "r"(SavedPar) : "memory");
  UINT32 Late = N976nObserveButtonRoute (TRUE, Mapped, MmioRead32);
  SetInterruptState (InterruptState);
  return Late;
}

