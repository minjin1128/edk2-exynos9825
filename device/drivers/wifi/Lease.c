// SPDX-License-Identifier: MIT
#include "Lease.h"

// PnP power callbacks are serialized. The AML exposes one immutable generation
// per ownership transaction, including across driver unload/reinstall.
NTSTATUS PortRelease(N976N_PORT_LEASE *lease, PORT_CALL call, void *context, PORT_METHOD reason)
{
    ULONG reply = 0;
    NTSTATUS status;

    if (reason != PortExit && reason != PortPowerExit)
        return STATUS_INVALID_PARAMETER;
    if (lease->Cookie == 0)
        return lease->Quarantined ? STATUS_DEVICE_HARDWARE_ERROR : STATUS_SUCCESS;
    lease->ExitCalls++;
    status = call(context, reason, lease->Cookie, &reply);
    if (NT_SUCCESS(status) && reply != lease->Cookie)
        status = STATUS_DEVICE_PROTOCOL_ERROR;
    lease->ExitStatus = status;
    if (!NT_SUCCESS(status)) {
        lease->Quarantined = TRUE;
        return status;
    }
    if (lease->Active)
        lease->LastReleased = lease->Cookie;
    else
        lease->LastFenced = lease->Cookie;
    lease->Cookie = 0;
    lease->Active = FALSE;
    lease->Quarantined = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS PortAcquire(N976N_PORT_LEASE *lease, PORT_CALL call, void *context)
{
    ULONG high = 0, reply = 0;
    NTSTATUS status;
    if (lease->Quarantined || lease->Active || lease->Cookie != 0)
        return STATUS_INVALID_DEVICE_STATE;
    status = call(context, PortGeneration, 0, &high);
    if (NT_SUCCESS(status) && high == MAXULONG)
        status = STATUS_INTEGER_OVERFLOW;
    if (!NT_SUCCESS(status)) {
        lease->EnterStatus = status;
        return status;
    }
    lease->Cookie = high + 1;
    lease->LastAttempt = lease->Cookie;
    lease->EnterCalls++;
    status = call(context, PortEnter, lease->Cookie, &reply);
    if (NT_SUCCESS(status) && reply != lease->Cookie)
        status = STATUS_DEVICE_PROTOCOL_ERROR;
    lease->EnterStatus = status;
    if (!NT_SUCCESS(status)) {
        // D0Exit is not guaranteed after a failed D0Entry. If execution
        // completed but the reply was lost the same-token DEXT retires it.
        // An unrecognised token must never modify an existing or foreign lease.
        PortRelease(lease, call, context, PortExit);
        return status;
    }
    lease->Active = TRUE;
    lease->LastAcquired = lease->Cookie;
    return STATUS_SUCCESS;
}
