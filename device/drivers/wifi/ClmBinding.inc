// SPDX-License-Identifier: MIT
// Included after CtlFast in Driver.c at PASSIVE, on the live D0 transport.
extern const unsigned char N976nStockClm[28736];

static BOOLEAN CtlClmOwned(CTRL_TRANSPORT *t, ULONGLONG run)
{
    return t && run && t->R.Run == run && t->R.Context && t->R.Check == CtlFast &&
           CtlFast(t->R.Context,t->Layout.Token,CtrlMaster) &&
           gN976nFwBoot.Token == t->Layout.Token && gN976nFwBoot.ModuleVid == 0x3353 &&
           gN976nFwBoot.BootStatus == STATUS_SUCCESS && gN976nFwBoot.Firmware.Stage == FwReady &&
           gN976nFwBoot.Firmware.Shared == t->Layout.Shared;
}

int CtrlScanVerifyClm(CTRL_TRANSPORT *t, ULONGLONG run, const UCHAR *bytes,
                      ULONG count, const UCHAR digest[32])
{
    UCHAR actual[32];
    if (KeGetCurrentIrql() != PASSIVE_LEVEL || bytes != N976nStockClm ||
        count != sizeof(N976nStockClm) || !digest || !CtlClmOwned(t,run))
        return 0;
    NTSTATUS status = BCryptHash(BCRYPT_SHA256_ALG_HANDLE,NULL,0,(PUCHAR)bytes,count,
                                 actual,sizeof(actual));
    return NT_SUCCESS(status) && RtlCompareMemory(actual,digest,sizeof(actual)) == sizeof(actual) &&
           CtlClmOwned(t,run);
}
