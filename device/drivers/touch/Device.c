/*++

Copyright (C) Microsoft Corporation, All Rights Reserved.

SPDX-Licence-Identifier: GPL-2.0
Copyright (c) 2017  Samsung Electronics Co., Ltd.
Copyright (c) 2017  Andi Shyti <andi@etezian.org>
					Andi Shyti <andi.shyti@samsung.com>

Copyright (c) 2022 - 2023  Morc - Richard Gráčik (TheMorc)
Based on TheMorc's S6SY761TouchBeyond0: https://github.com/TheMorc/S6SY761TouchBeyond0

Module Name:


	S6SY761TouchBeyond0.c

Abstract:F

	This module contains the implementation of the driver

Environment:

	Windows Driver Framework (WDF)

--*/

#include "Device.h"
#include "IrqResources.h"
#include "IrqServicePolicy.h"
#include "N976nBusIrq.h"
#include "Y771Event.h"
#include "N976nWdfResources.h"
#include "ClockShare.h"
#define IRQ1_TRACE_MODULE 2
#include "Irq1Trace.h"
#include "TapFlow.h"
#include "WarmLeaseTrace.h"

/* Y771 touch uses a passive GPIO interrupt to publish HID reports. The
 * HSI2C controller has a separate primary interrupt for FIFO/completion. */


NTSTATUS
RequestGetHidXferPacket_ToReadFromDevice(
	_In_  WDFREQUEST        Request,
	_Out_ HID_XFER_PACKET* Packet
)
{
	NTSTATUS                status;
	WDF_REQUEST_PARAMETERS  params;

	WDF_REQUEST_PARAMETERS_INIT(&params);
	WdfRequestGetParameters(Request, &params);

	if (params.Parameters.DeviceIoControl.OutputBufferLength < sizeof(HID_XFER_PACKET)) {
		status = STATUS_BUFFER_TOO_SMALL;
		KdPrint(("RequestGetHidXferPacket: invalid HID_XFER_PACKET\n"));
		return status;
	}

	RtlCopyMemory(Packet, WdfRequestWdmGetIrp(Request)->UserBuffer, sizeof(HID_XFER_PACKET));
	return STATUS_SUCCESS;
}

NTSTATUS
RequestGetHidXferPacket_ToWriteToDevice(
	_In_  WDFREQUEST        Request,
	_Out_ HID_XFER_PACKET* Packet
)
{
	NTSTATUS                status;
	WDF_REQUEST_PARAMETERS  params;

	WDF_REQUEST_PARAMETERS_INIT(&params);
	WdfRequestGetParameters(Request, &params);

	if (params.Parameters.DeviceIoControl.InputBufferLength < sizeof(HID_XFER_PACKET)) {
		status = STATUS_BUFFER_TOO_SMALL;
		KdPrint(("RequestGetHidXferPacket: invalid HID_XFER_PACKET\n"));
		return status;
	}

	RtlCopyMemory(Packet, WdfRequestWdmGetIrp(Request)->UserBuffer, sizeof(HID_XFER_PACKET));
	return STATUS_SUCCESS;
}


#define S6SY761_MASK_LEFT_EVENTS N976N_Y771_REMAINING_MASK
#define S6SY761_EVENT_SIZE N976N_Y771_EVENT_BYTES
#define S6SY761_EVENT_COUNT  (S6SY761_MASK_LEFT_EVENTS + 1)
#define S6SY761_SPB_TIMEOUT_MS 250

C_ASSERT(S6SY761_EVENT_COUNT == 32);
C_ASSERT(S6SY761_INPUT_REPORT_QUEUE_DEPTH >= S6SY761_EVENT_COUNT);

#define S6SY761_MASK_TOUCH_STATE 0xc0
#define S6SY761_MASK_TID 0x3c
#define S6SY761_MASK_EID 0x03
#define S6SY761_MASK_X 0xf0
#define S6SY761_MASK_Y 0x0f

#define S6SY761_TS_NONE 0x00
#define S6SY761_TS_PRESS 0x01
#define S6SY761_TS_MOVE 0x02
#define S6SY761_TS_RELEASE 0x03

/* event id */
#define S6SY761_EVENT_ID_COORDINATE	0x00
#define S6SY761_EVENT_ID_STATUS		0x01
#define S6SY761_COORDINATE_MAX		0x0FFF

BYTE S6SY761_READ_ALL_EVENTS[1] = { 0x61 }; //read all events
BYTE S6SY761_READ_ONE_EVENT[1] = { 0x60 }; //read single event
BYTE S6SY761_CLEAR_EVENT_STACK[1] = { 0x62 }; //drain all last commands
BYTE S6SY761_SENSE_ON[1] = { 0x10 }; //enable sensing

UINT8 eventbuf[S6SY761_EVENT_SIZE * S6SY761_EVENT_COUNT];

ULONG XRevert = 0;
ULONG YRevert = 0;
ULONG XYExchange = 0;
ULONG XMin = 0;
ULONG XMax = S6SY761_COORDINATE_MAX;
ULONG YMin = 0;
ULONG YMax = S6SY761_COORDINATE_MAX;

static
VOID
RecordStartValues(
	_In_ WDFDEVICE Device,
	_In_ ULONG Stage,
	_In_ NTSTATUS Status
)
{
	WDFKEY key;
	UNICODE_STRING stageName;
	UNICODE_STRING statusName;
	NTSTATUS registryStatus;

	registryStatus = WdfDeviceOpenRegistryKey(
		Device,
		PLUGPLAY_REGKEY_DEVICE,
		KEY_SET_VALUE,
		WDF_NO_OBJECT_ATTRIBUTES,
		&key);
	if (!NT_SUCCESS(registryStatus))
	{
		return;
	}

	RtlInitUnicodeString(&stageName, L"TouchStartStage");
	RtlInitUnicodeString(&statusName, L"TouchStartStatus");
	WdfRegistryAssignULong(key, &stageName, Stage);
	WdfRegistryAssignULong(key, &statusName, (ULONG)Status);
	WdfRegistryClose(key);
}

static
VOID
RecordStartValue(
	_In_ WDFDEVICE Device,
	_In_ PCWSTR Name,
	_In_ ULONG Value
)
{
	WDFKEY key;
	UNICODE_STRING valueName;
	NTSTATUS registryStatus;

	registryStatus = WdfDeviceOpenRegistryKey(
		Device,
		PLUGPLAY_REGKEY_DEVICE,
		KEY_SET_VALUE,
		WDF_NO_OBJECT_ATTRIBUTES,
		&key);
	if (!NT_SUCCESS(registryStatus))
	{
		return;
	}

	RtlInitUnicodeString(&valueName, Name);
	WdfRegistryAssignULong(key, &valueName, Value);
	WdfRegistryClose(key);
}

static
VOID
TouchResetInputStateLocked(
	_Inout_ PDEVICE_CONTEXT DeviceContext
)
{
	RtlZeroMemory(DeviceContext->Contacts, sizeof(DeviceContext->Contacts));
	RtlZeroMemory(DeviceContext->CommittedContacts, sizeof(DeviceContext->CommittedContacts));
	RtlZeroMemory(&DeviceContext->RecoveryReport, sizeof(DeviceContext->RecoveryReport));
	DeviceContext->RecoveryPending = FALSE;
	DeviceContext->InputResetPending = FALSE;
	RtlZeroMemory(DeviceContext->InputReports, sizeof(DeviceContext->InputReports));
	RtlZeroMemory(DeviceContext->InputReportIsMove, sizeof(DeviceContext->InputReportIsMove));
	DeviceContext->InputReportHead = 0;
	DeviceContext->InputReportTail = 0;
	DeviceContext->InputReportCount = 0;
}

static
VOID
TouchInitializeReport(
	_Out_ inputReport54_t* Report
)
{
	ULONGLONG scanTime;

	RtlZeroMemory(Report, sizeof(*Report));
	Report->reportId = CONTROL_FEATURE_REPORT_ID;
	scanTime = KeQueryInterruptTime() / 1000ULL;
	Report->DIG_TouchScreenScanTimeLow = (BYTE)(scanTime & 0xff);
	Report->DIG_TouchScreenScanTimeHigh =
		(BYTE)((scanTime >> 8) & 0xff);
}

static
VOID
TouchAppendContact(
	_Inout_ inputReport54_t* Report,
	_In_ UCHAR ContactId,
	_In_ UCHAR FingerState,
	_In_ USHORT X,
	_In_ USHORT Y
)
{
	ULONG pointOffset;

	pointOffset =
		(ULONG)Report->DIG_TouchScreenContactCount * (ULONG)sizeof(inputpoint);
	Report->points[pointOffset + 0] = FingerState;
	Report->points[pointOffset + 1] = ContactId;
	Report->points[pointOffset + 2] = (BYTE)(X & 0xff);
	Report->points[pointOffset + 3] = (BYTE)((X >> 8) & 0x0f);
	Report->points[pointOffset + 4] = (BYTE)(Y & 0xff);
	Report->points[pointOffset + 5] = (BYTE)((Y >> 8) & 0x0f);
	Report->DIG_TouchScreenContactCount++;
}

static
BOOLEAN
TouchBuildCurrentReportLocked(
	_Inout_ PDEVICE_CONTEXT DeviceContext,
	_Out_ inputReport54_t* Report
)
{
	ULONG contactId;

	TouchInitializeReport(Report);

	for (contactId = 0; contactId < S6SY761_MAX_CONTACTS; contactId++)
	{
		S6SY761_CONTACT_STATE* contact = &DeviceContext->Contacts[contactId];

		if (contact->Active)
		{
			TouchAppendContact(
				Report,
				(UCHAR)contactId,
				0x01,
				contact->X,
				contact->Y);
		}
		else if (contact->ReleasePending)
		{
			TouchAppendContact(
				Report,
				(UCHAR)contactId,
				0x00,
				contact->X,
				contact->Y);
		}
	}

	return Report->DIG_TouchScreenContactCount != 0;
}

/* Flush only uncommitted work. The reserved recovery slot is immutable until
 * successful copy/commit; repeated faults cannot reconstruct its coordinates. */
static
BOOLEAN
TouchBeginRecoveryLocked(
    _Inout_ PDEVICE_CONTEXT DeviceContext
)
{
    ULONG contactId;

    if (DeviceContext->InputStopping)
        return FALSE;

    if (DeviceContext->InputReportCount != 0)
        InterlockedIncrement(&DeviceContext->InputQueueFlushCount);
    DeviceContext->InputReportHead = 0;
    DeviceContext->InputReportTail = 0;
    DeviceContext->InputReportCount = 0;
    RtlZeroMemory(DeviceContext->Contacts, sizeof(DeviceContext->Contacts));

    if (DeviceContext->RecoveryPending)
        return TRUE;

    TouchInitializeReport(&DeviceContext->RecoveryReport);
    for (contactId = 0; contactId < S6SY761_MAX_CONTACTS; contactId++)
    {
        const S6SY761_COMMITTED_CONTACT_STATE* contact =
            &DeviceContext->CommittedContacts[contactId];
        if (contact->Active)
            TouchAppendContact(&DeviceContext->RecoveryReport, (UCHAR)contactId,
                0x00, contact->X, contact->Y);
    }
    DeviceContext->RecoveryPending =
        DeviceContext->RecoveryReport.DIG_TouchScreenContactCount != 0;
    return DeviceContext->RecoveryPending;
}

/* Called only after successful output copy, with InputLock held. Validate the
 * whole internal report before any ledger mutation. These are commit records,
 * not evidence that a Windows application has consumed the event. */
static
BOOLEAN
TouchCommitReportLocked(
    _Inout_ PDEVICE_CONTEXT DeviceContext,
    _In_ const inputReport54_t* Report
)
{
    ULONG pointIndex;
    ULONG seenMask = 0;
    ULONG pointCount = Report->DIG_TouchScreenContactCount;

    if (Report->reportId != CONTROL_FEATURE_REPORT_ID ||
        pointCount == 0 || pointCount > S6SY761_MAX_CONTACTS)
        return FALSE;

    for (pointIndex = 0; pointIndex < pointCount; pointIndex++)
    {
        ULONG offset = pointIndex * (ULONG)sizeof(inputpoint);
        UCHAR state = Report->points[offset];
        UCHAR id = Report->points[offset + 1];
        USHORT x = (USHORT)(Report->points[offset + 2] |
            ((USHORT)Report->points[offset + 3] << 8));
        USHORT y = (USHORT)(Report->points[offset + 4] |
            ((USHORT)Report->points[offset + 5] << 8));
        ULONG bit;
        const S6SY761_COMMITTED_CONTACT_STATE* contact;

        if (id >= S6SY761_MAX_CONTACTS || state > 1 ||
            x > N976N_Y771_COORDINATE_MAX || y > N976N_Y771_COORDINATE_MAX)
            return FALSE;
        bit = 1UL << id;
        if ((seenMask & bit) != 0)
            return FALSE;
        seenMask |= bit;
        contact = &DeviceContext->CommittedContacts[id];
        if (state == 0 && (!contact->Active || contact->X != x || contact->Y != y))
            return FALSE;
    }
    /* Current/recovery builders emit a complete active-contact snapshot. */
    for (pointIndex = 0; pointIndex < S6SY761_MAX_CONTACTS; pointIndex++)
    {
        if (DeviceContext->CommittedContacts[pointIndex].Active &&
            (seenMask & (1UL << pointIndex)) == 0)
            return FALSE;
    }
    for (pointIndex = 0; pointIndex < pointCount; pointIndex++)
    {
        ULONG offset = pointIndex * (ULONG)sizeof(inputpoint);
        S6SY761_COMMITTED_CONTACT_STATE* contact =
            &DeviceContext->CommittedContacts[Report->points[offset + 1]];
        contact->Active = Report->points[offset] != 0;
        contact->X = (USHORT)(Report->points[offset + 2] |
            ((USHORT)Report->points[offset + 3] << 8));
        contact->Y = (USHORT)(Report->points[offset + 4] |
            ((USHORT)Report->points[offset + 5] << 8));
    }
    return TRUE;
}

static
BOOLEAN
TouchReportCanCoalesce(
	_In_ const inputReport54_t* Report,
	_Out_ PULONG ActiveContactMask
)
{
	ULONG activeContactMask = 0;
	ULONG pointIndex;
	ULONG pointCount;

	*ActiveContactMask = 0;
	pointCount = Report->DIG_TouchScreenContactCount;
	if ((pointCount == 0) || (pointCount > S6SY761_MAX_CONTACTS))
	{
		return FALSE;
	}

	for (pointIndex = 0; pointIndex < pointCount; pointIndex++)
	{
		ULONG pointOffset = pointIndex * (ULONG)sizeof(inputpoint);
		UCHAR fingerState = Report->points[pointOffset + 0];
		UCHAR contactId = Report->points[pointOffset + 1];
		ULONG contactBit;

		if (((fingerState & 0x01) == 0) ||
			(contactId >= S6SY761_MAX_CONTACTS))
		{
			return FALSE;
		}

		contactBit = 1UL << contactId;
		if ((activeContactMask & contactBit) != 0)
		{
			return FALSE;
		}

		activeContactMask |= contactBit;
	}

	*ActiveContactMask = activeContactMask;
	return TRUE;
}

static
BOOLEAN
TouchEnqueueReportLocked(
	_Inout_ PDEVICE_CONTEXT DeviceContext,
	_In_ const inputReport54_t* Report,
	_In_ BOOLEAN IsMove,
	_In_ ULONGLONG FlowId
)
{
	ULONG activeContactMask;

	if (IsMove && (DeviceContext->InputReportCount != 0) &&
		TouchReportCanCoalesce(Report, &activeContactMask))
	{
		ULONG tailIndex =
			(DeviceContext->InputReportTail +
			 S6SY761_INPUT_REPORT_QUEUE_DEPTH - 1) %
			S6SY761_INPUT_REPORT_QUEUE_DEPTH;
		ULONG queuedActiveContactMask;
		inputReport54_t* queuedReport =
			&DeviceContext->InputReports[tailIndex];

		// Keep the first down's position and scan time, even under backpressure.
		if (DeviceContext->InputReportIsMove[tailIndex] &&
			TouchReportCanCoalesce(
				queuedReport,
				&queuedActiveContactMask) &&
			(queuedActiveContactMask == activeContactMask))
		{
			RtlCopyMemory(
				queuedReport,
				Report,
				sizeof(*queuedReport));
			DeviceContext->InputReportFlowId[tailIndex] = FlowId;
			TapReportStage(FlowId,FALSE,STATUS_SUCCESS,Report);
			InterlockedIncrement(
				&DeviceContext->InputReportCoalesceCount);
			return TRUE;
		}
	}

	if (DeviceContext->InputReportCount == S6SY761_INPUT_REPORT_QUEUE_DEPTH)
	{
		return FALSE;
	}

	DeviceContext->InputReportIsMove[DeviceContext->InputReportTail] = IsMove;
	DeviceContext->InputReportFlowId[DeviceContext->InputReportTail] = FlowId;
	DeviceContext->InputReports[DeviceContext->InputReportTail] = *Report;
	DeviceContext->InputReportTail =
		(DeviceContext->InputReportTail + 1) %
		S6SY761_INPUT_REPORT_QUEUE_DEPTH;
	DeviceContext->InputReportCount++;
	TapReportStage(FlowId,FALSE,STATUS_SUCCESS,Report);
	return TRUE;
}

static
BOOLEAN
TouchQueueCurrentReportLocked(
	_Inout_ PDEVICE_CONTEXT DeviceContext,
	_In_ BOOLEAN IsMove,
	_In_ ULONGLONG FlowId
)
{
	inputReport54_t report;
	ULONG contactId;

	if (DeviceContext->InputStopping || DeviceContext->RecoveryPending)
	{
		return FALSE;
	}

	if (!TouchBuildCurrentReportLocked(DeviceContext, &report))
	{
		return FALSE;
	}

	if (!TouchEnqueueReportLocked(DeviceContext, &report, IsMove, FlowId))
	{
		return TouchBeginRecoveryLocked(DeviceContext);
	}

	for (contactId = 0; contactId < S6SY761_MAX_CONTACTS; contactId++)
	{
		DeviceContext->Contacts[contactId].ReleasePending = FALSE;
	}
	return TRUE;
}

/* SEC73: parser-to-HID adaptation; caller holds InputLock. No bus access. */
static
BOOLEAN
TouchApplyDecodedEventLocked(
    _Inout_ PDEVICE_CONTEXT DeviceContext,
    _In_ const N976N_Y771_EVENT* Event,
    _In_ ULONGLONG FlowId
)
{
    S6SY761_CONTACT_STATE* contact;
    BOOLEAN isMove;
    if (DeviceContext->InputStopping || DeviceContext->RecoveryPending || Event == NULL ||
        Event->ContactIndex >= S6SY761_MAX_CONTACTS ||
        Event->Action < N976nY771Press || Event->Action > N976nY771Release ||
        Event->X > N976N_Y771_COORDINATE_MAX || Event->Y > N976N_Y771_COORDINATE_MAX)
        return FALSE;
    contact = &DeviceContext->Contacts[Event->ContactIndex];
    if (Event->Action == N976nY771Release) {
        if (!contact->Active) return FALSE;
        contact->Active = FALSE;
        contact->ReleasePending = TRUE;
        /* HID lift keeps the preceding Tip=1 coordinates, not raw lift X/Y. */
        return TouchQueueCurrentReportLocked(DeviceContext, FALSE, FlowId);
    }
    /* Fault recovery requires a new explicit press. Duplicate presses do not
     * silently create a new generation for an already active contact ID. */
    if ((Event->Action == N976nY771Move && !contact->Active) ||
        (Event->Action == N976nY771Press && contact->Active))
        return FALSE;
    isMove = Event->Action == N976nY771Move;
    contact->Active = TRUE;
    contact->ReleasePending = FALSE;
    contact->X = Event->X;
    contact->Y = Event->Y;
    return TouchQueueCurrentReportLocked(DeviceContext, isMove, FlowId);
}

static
VOID
TouchDrainInputReports(
    _Inout_ PDEVICE_CONTEXT DeviceContext
)
{
    for (;;)
    {
        ULONG pendingRequests;
        BOOLEAN pairReady;

        if (InterlockedCompareExchange(&DeviceContext->InputDrainActive, 1, 0) != 0)
            return;

        for (;;)
        {
            WDFREQUEST request;
            inputReport54_t report;
            NTSTATUS status;
            BOOLEAN recovery;
            ULONGLONG flowId;

            WdfWaitLockAcquire(DeviceContext->InputLock, NULL);
            if (DeviceContext->InputStopping ||
                (!DeviceContext->RecoveryPending && DeviceContext->InputReportCount == 0))
            {
                WdfWaitLockRelease(DeviceContext->InputLock);
                break;
            }
            status = WdfIoQueueRetrieveNextRequest(DeviceContext->ManualQueue, &request);
            if (!NT_SUCCESS(status))
            {
                WdfWaitLockRelease(DeviceContext->InputLock);
                break;
            }

            recovery = DeviceContext->RecoveryPending;
            flowId = recovery ? 0 : DeviceContext->InputReportFlowId[DeviceContext->InputReportHead];
            report = recovery ? DeviceContext->RecoveryReport :
                DeviceContext->InputReports[DeviceContext->InputReportHead];
            status = RequestCopyFromBuffer(request, &report, sizeof(report));
            if (NT_SUCCESS(status))
            {
                if (!TouchCommitReportLocked(DeviceContext, &report))
                {
                    /* Internal report inconsistency must not advance the ledger
                     * or silently discard a pending release. No late cancellation. */
                    status = STATUS_DATA_ERROR;
                    WdfRequestSetInformation(request, 0);
                }
                else if (recovery)
                {
                    DeviceContext->RecoveryPending = FALSE;
                }
                else
                {
                    DeviceContext->InputReportHead =
                        (DeviceContext->InputReportHead + 1) % S6SY761_INPUT_REPORT_QUEUE_DEPTH;
                    DeviceContext->InputReportCount--;
                }
            }
            WdfWaitLockRelease(DeviceContext->InputLock);
            /* Keep the single drainer owned across completion: upper-layer
             * callbacks cannot overtake this report with a recovery/new press. */
            WdfRequestComplete(request, status);
            TapReportStage(flowId,TRUE,status,&report);
            InterlockedIncrement(&DeviceContext->InputReportCompleteCount);
        }

        pendingRequests = 0;
        WdfWaitLockAcquire(DeviceContext->InputLock, NULL);
        /* Stop can race with completion outside the lock. Retire that request
         * before clearing its committed state; never wait while holding a lock. */
        if (DeviceContext->InputResetPending)
            TouchResetInputStateLocked(DeviceContext);
        InterlockedExchange(&DeviceContext->InputDrainActive, 0);
        WdfIoQueueGetState(DeviceContext->ManualQueue, &pendingRequests, NULL);
        pairReady = !DeviceContext->InputStopping &&
            (DeviceContext->RecoveryPending || DeviceContext->InputReportCount != 0) &&
            pendingRequests != 0;
        WdfWaitLockRelease(DeviceContext->InputLock);
        if (!pairReady)
            return;
    }
}

static
BOOLEAN
TouchAnyContactActiveLocked(
	_In_ PDEVICE_CONTEXT DeviceContext
)
{
	ULONG contactId;

	for (contactId = 0; contactId < S6SY761_MAX_CONTACTS; contactId++)
	{
		if (DeviceContext->Contacts[contactId].Active)
		{
			return TRUE;
		}
	}
	return FALSE;
}

static
VOID
TouchArmHoldTimer(
    _Inout_ PDEVICE_CONTEXT DeviceContext
)
{
    /* Recheck under the same lock as recovery: a prior anyActive sample may
     * have become stale before this call. An already armed callback is harmless
     * because it also checks the barrier before generating/rearming. */
    WdfWaitLockAcquire(DeviceContext->InputLock, NULL);
    if (!DeviceContext->InputStopping && !DeviceContext->RecoveryPending &&
        TouchAnyContactActiveLocked(DeviceContext) &&
        InterlockedCompareExchange(&DeviceContext->HoldTimerArmed, 1, 0) == 0)
    {
        WdfTimerStart(DeviceContext->HoldTimer,
            WDF_REL_TIMEOUT_IN_MS(S6SY761_HOLD_REPEAT_MS));
    }
    WdfWaitLockRelease(DeviceContext->InputLock);
}

//
// Held-contact repeat (see DEVICE_CONTEXT.HoldTimer). Only repeats into an EMPTY report queue, so a slow
// reader never accumulates stale copies; the repeat is queued as a move, which the queue coalesces.
//
VOID
TouchHoldTimerFunc(
	_In_ WDFTIMER Timer
)
{
	PDEVICE_CONTEXT pDevice;
	BOOLEAN         anyActive;
	BOOLEAN         queued;

	pDevice = GetDeviceContext((WDFDEVICE)WdfTimerGetParentObject(Timer));
	InterlockedExchange(&pDevice->HoldTimerArmed, 0);
	queued = FALSE;

	WdfWaitLockAcquire(pDevice->InputLock, NULL);
	anyActive = !pDevice->InputStopping && !pDevice->RecoveryPending &&
        TouchAnyContactActiveLocked(pDevice);
	if (anyActive && (pDevice->InputReportCount == 0))
	{
		queued = TouchQueueCurrentReportLocked(pDevice, TRUE, 0);
	}
	WdfWaitLockRelease(pDevice->InputLock);

	if (queued)
	{
		InterlockedIncrement(&pDevice->HoldRepeatCount);
		TouchDrainInputReports(pDevice);
	}
	if (anyActive)
	{
		TouchArmHoldTimer(pDevice);
	}
}

static
VOID
TouchQueueAllUpReport(
    _Inout_ PDEVICE_CONTEXT DeviceContext
)
{
    BOOLEAN queued;
    WdfWaitLockAcquire(DeviceContext->InputLock, NULL);
    queued = TouchBeginRecoveryLocked(DeviceContext);
    WdfWaitLockRelease(DeviceContext->InputLock);
    if (queued)
        TouchDrainInputReports(DeviceContext);
}

static
VOID
TouchStopInput(
    _Inout_ PDEVICE_CONTEXT DeviceContext
)
{
    WdfWaitLockAcquire(DeviceContext->InputLock, NULL);
    DeviceContext->InputStopping = TRUE;
    if (InterlockedCompareExchange(&DeviceContext->InputDrainActive, 0, 0) != 0)
        DeviceContext->InputResetPending = TRUE;
    else
        TouchResetInputStateLocked(DeviceContext);
    WdfWaitLockRelease(DeviceContext->InputLock);
    /* SEC76 caller joins both actual timers before final PnP teardown. */
}

#define DEFINE_GUID2(name, l, w1, w2, b1, b2, b3, b4, b5, b6, b7, b8) \
        EXTERN_C const GUID DECLSPEC_SELECTANY name \
                = { l, w1, w2, { b1, b2,  b3,  b4,  b5,  b6,  b7,  b8 } }





typedef struct
{
	BYTE  reportId;                                 // Report ID = 0x54 (84) 'T'
													   // Collection: TouchScreen
	BYTE  DIG_TouchScreenContactCountMaximum;       // Usage 0x000D0055: Contact Count Maximum, Value = 0 to 10
} featureReport54_t;

//
// This is the default report descriptor for the virtual Hid device returned
// by the mini driver in response to IOCTL_HID_GET_REPORT_DESCRIPTOR.
//
/*HID_REPORT_DESCRIPTOR       G_DefaultReportDescriptor[] = {
	0x06,0x00, 0xFF,                // USAGE_PAGE (Vender Defined Usage Page)
	0x09,0x01,                      // USAGE (Vendor Usage 0x01)
	0xA1,0x01,                      // COLLECTION (Application)
	0x85,CONTROL_FEATURE_REPORT_ID,    // REPORT_ID (1)
	0x09,0x01,                         // USAGE (Vendor Usage 0x01)
	0x15,0x00,                         // LOGICAL_MINIMUM(0)
	0x26,0xff, 0x00,                   // LOGICAL_MAXIMUM(255)
	0x75,0x08,                         // REPORT_SIZE (0x08)
	0x96,(FEATURE_REPORT_SIZE_CB & 0xff), (FEATURE_REPORT_SIZE_CB >> 8), // REPORT_COUNT
	0xB1,0x00,                         // FEATURE (Data,Ary,Abs)
	0x09,0x01,                         // USAGE (Vendor Usage 0x01)
	0x75,0x08,                         // REPORT_SIZE (0x08)
	0x96,(INPUT_REPORT_SIZE_CB & 0xff), (INPUT_REPORT_SIZE_CB >> 8), // REPORT_COUNT
	0x81,0x00,                         // INPUT (Data,Ary,Abs)
	0x09,0x01,                         // USAGE (Vendor Usage 0x01)
	0x75,0x08,                         // REPORT_SIZE (0x08)
	0x96,(OUTPUT_REPORT_SIZE_CB & 0xff), (OUTPUT_REPORT_SIZE_CB >> 8), // REPORT_COUNT
	0x91,0x00,                         // OUTPUT (Data,Ary,Abs)
	0xC0,                           // END_COLLECTION
};*/

/* SEC73 build-only descriptor: identity logical X/Y0..4095. Reference S9+
 * physical inches are not an N976N measurement; unit/physical maxima are unset.
 * A future runnable touchscreen requires measured physical geometry and HID
 * qualification. This disabled build does not claim that contract is complete. */
HID_REPORT_DESCRIPTOR       G_DefaultReportDescriptor[] = {
	0x05, 0x0D,     // (GLOBAL) USAGE_PAGE         0x000D Digitizer Device Page
	0x09, 0x04,     //   (LOCAL)USAGE              0x000D0004 Touch Screen(Application Collection)
	0xA1, 0x01,     //   (MAIN)COLLECTION         0x01 Application(Usage = 0x000D0004: Page = Digitizer Device Page, Usage = Touch Screen, Type = Application Collection)
	0x85, 0x54,     //     (GLOBAL)REPORT_ID          0x54 (84) 'T'

	0x09, 0x22,     //     (LOCAL)USAGE              0x000D0022 Finger(Logical Collection)
	0xA1, 0x02,     //     (MAIN)COLLECTION         0x02 Logical(Usage = 0x000D0022: Page = Digitizer Device Page, Usage = Finger, Type = Logical Collection)
	0x09, 0x42,     //       (LOCAL)USAGE              0x000D0042 Tip Switch(Momentary Control)
	0x14,           //    (GLOBAL)LOGICAL_MINIMUM(0)
	0x25, 0x01,     //       (GLOBAL)LOGICAL_MAXIMUM    0x01 (1)
	0x75, 0x01,     //       (GLOBAL)REPORT_SIZE        0x01 (1) Number of bits per field
	0x95, 0x01,     //       (GLOBAL)REPORT_COUNT       0x01 (1) Number of fields
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 1 bit) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x95, 0x07,     //       (GLOBAL)REPORT_COUNT       0x07 (7) padding bits
	0x81, 0x03,     //       (MAIN)INPUT                Constant padding
	0x75, 0x08,     //       (GLOBAL)REPORT_SIZE        0x08 (8) Number of bits per field
	0x09, 0x51,     //       (LOCAL)USAGE              0x000D0051 Contact Identifier(Dynamic Value)
	0x25, 0x09,     //       (GLOBAL)LOGICAL_MAXIMUM    0x09 (9)
	0x95, 0x01,     //       (GLOBAL)REPORT_COUNT       0x01 (1) Number of fields
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 8 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x05, 0x01,     //       (GLOBAL)USAGE_PAGE         0x0001 Generic Desktop Page
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //46 47
	0x75, 0x10,     //       (GLOBAL)REPORT_SIZE        0x10 (16) Number of bits per field
	0x55, 0x00,     //       (GLOBAL)UNIT_EXPONENT       0 (build-only)
	0x65, 0x00,     //       (GLOBAL)UNIT                None (unmeasured)
	0x09, 0x30,     //       (LOCAL)USAGE              0x00010030 X(Dynamic Value)
	0x34,           //       (GLOBAL)PHYSICAL_MINIMUM    0
	0x46, 0x00, 0x00, //     (GLOBAL)PHYSICAL_MAXIMUM    unset (build-only)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //55 56
	0x46, 0x00, 0x00,   // (GLOBAL) PHYSICAL_MAXIMUM   unset (build-only)
	0x09, 0x31,     //       (LOCAL)USAGE              0x00010031 Y(Dynamic Value)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0xC0,           // (MAIN)   END_COLLECTION     Logical

	0x05, 0x0D,     // (GLOBAL) USAGE_PAGE         0x000D Digitizer Device Page
	0x09, 0x22,     //     (LOCAL)USAGE              0x000D0022 Finger(Logical Collection)
	0xA1, 0x02,     //     (MAIN)COLLECTION         0x02 Logical(Usage = 0x000D0022: Page = Digitizer Device Page, Usage = Finger, Type = Logical Collection)
	0x09, 0x42,     //       (LOCAL)USAGE              0x000D0042 Tip Switch(Momentary Control)
	0x25, 0x01,     //       (GLOBAL)LOGICAL_MAXIMUM    0x01 (1)
	0x75, 0x01,     //       (GLOBAL)REPORT_SIZE        0x01 (1) Number of bits per field
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 1 bit) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x95, 0x07,     //       (GLOBAL)REPORT_COUNT       0x07 (7) padding bits
	0x81, 0x03,     //       (MAIN)INPUT                Constant padding
	0x75, 0x08,     //       (GLOBAL)REPORT_SIZE        0x08 (8) Number of bits per field
	0x95, 0x01,     //       (GLOBAL)REPORT_COUNT       0x01 (1) Number of fields
	0x09, 0x51,     //       (LOCAL)USAGE              0x000D0051 Contact Identifier(Dynamic Value)
	0x25, 0x09,     //       (GLOBAL)LOGICAL_MAXIMUM    0x09 (9)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 8 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x05, 0x01,     //       (GLOBAL)USAGE_PAGE         0x0001 Generic Desktop Page
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //99 100
	0x75, 0x10,     //       (GLOBAL)REPORT_SIZE        0x10 (16) Number of bits per field
	0x55, 0x00,     //       (GLOBAL)UNIT_EXPONENT       0 (build-only)
	0x65, 0x00,     //       (GLOBAL)UNIT                None (unmeasured)
	0x09, 0x30,     //       (LOCAL)USAGE              0x00010030 X(Dynamic Value)
	0x34,           //       (GLOBAL)PHYSICAL_MINIMUM    0
	0x46, 0x00, 0x00, //     (GLOBAL)PHYSICAL_MAXIMUM    unset (build-only)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //108 109
	0x46, 0x00, 0x00,   // (GLOBAL) PHYSICAL_MAXIMUM   unset (build-only)
	0x09, 0x31,     //       (LOCAL)USAGE              0x00010031 Y(Dynamic Value)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0xC0,           // (MAIN)   END_COLLECTION     Logical

	0x05, 0x0D,     // (GLOBAL) USAGE_PAGE         0x000D Digitizer Device Page
	0x09, 0x22,     //     (LOCAL)USAGE              0x000D0022 Finger(Logical Collection)
	0xA1, 0x02,     //     (MAIN)COLLECTION         0x02 Logical(Usage = 0x000D0022: Page = Digitizer Device Page, Usage = Finger, Type = Logical Collection)
	0x09, 0x42,     //       (LOCAL)USAGE              0x000D0042 Tip Switch(Momentary Control)
	0x25, 0x01,     //       (GLOBAL)LOGICAL_MAXIMUM    0x01 (1)
	0x75, 0x01,     //       (GLOBAL)REPORT_SIZE        0x01 (1) Number of bits per field
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 1 bit) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x95, 0x07,     //       (GLOBAL)REPORT_COUNT       0x07 (7) padding bits
	0x81, 0x03,     //       (MAIN)INPUT                Constant padding
	0x75, 0x08,     //       (GLOBAL)REPORT_SIZE        0x08 (8) Number of bits per field
	0x95, 0x01,     //       (GLOBAL)REPORT_COUNT       0x01 (1) Number of fields
	0x09, 0x51,     //       (LOCAL)USAGE              0x000D0051 Contact Identifier(Dynamic Value)
	0x25, 0x09,     //       (GLOBAL)LOGICAL_MAXIMUM    0x09 (9)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 8 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x05, 0x01,     //       (GLOBAL)USAGE_PAGE         0x0001 Generic Desktop Page
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //99 100
	0x75, 0x10,     //       (GLOBAL)REPORT_SIZE        0x10 (16) Number of bits per field
	0x55, 0x00,     //       (GLOBAL)UNIT_EXPONENT       0 (build-only)
	0x65, 0x00,     //       (GLOBAL)UNIT                None (unmeasured)
	0x09, 0x30,     //       (LOCAL)USAGE              0x00010030 X(Dynamic Value)
	0x34,           //       (GLOBAL)PHYSICAL_MINIMUM    0
	0x46, 0x00, 0x00, //     (GLOBAL)PHYSICAL_MAXIMUM    unset (build-only)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //108 109
	0x46, 0x00, 0x00,   // (GLOBAL) PHYSICAL_MAXIMUM   unset (build-only)
	0x09, 0x31,     //       (LOCAL)USAGE              0x00010031 Y(Dynamic Value)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0xC0,           // (MAIN)   END_COLLECTION     Logical

	0x05, 0x0D,     // (GLOBAL) USAGE_PAGE         0x000D Digitizer Device Page
	0x09, 0x22,     //     (LOCAL)USAGE              0x000D0022 Finger(Logical Collection)
	0xA1, 0x02,     //     (MAIN)COLLECTION         0x02 Logical(Usage = 0x000D0022: Page = Digitizer Device Page, Usage = Finger, Type = Logical Collection)
	0x09, 0x42,     //       (LOCAL)USAGE              0x000D0042 Tip Switch(Momentary Control)
	0x25, 0x01,     //       (GLOBAL)LOGICAL_MAXIMUM    0x01 (1)
	0x75, 0x01,     //       (GLOBAL)REPORT_SIZE        0x01 (1) Number of bits per field
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 1 bit) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x95, 0x07,     //       (GLOBAL)REPORT_COUNT       0x07 (7) padding bits
	0x81, 0x03,     //       (MAIN)INPUT                Constant padding
	0x75, 0x08,     //       (GLOBAL)REPORT_SIZE        0x08 (8) Number of bits per field
	0x95, 0x01,     //       (GLOBAL)REPORT_COUNT       0x01 (1) Number of fields
	0x09, 0x51,     //       (LOCAL)USAGE              0x000D0051 Contact Identifier(Dynamic Value)
	0x25, 0x09,     //       (GLOBAL)LOGICAL_MAXIMUM    0x09 (9)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 8 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x05, 0x01,     //       (GLOBAL)USAGE_PAGE         0x0001 Generic Desktop Page
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //99 100
	0x75, 0x10,     //       (GLOBAL)REPORT_SIZE        0x10 (16) Number of bits per field
	0x55, 0x00,     //       (GLOBAL)UNIT_EXPONENT       0 (build-only)
	0x65, 0x00,     //       (GLOBAL)UNIT                None (unmeasured)
	0x09, 0x30,     //       (LOCAL)USAGE              0x00010030 X(Dynamic Value)
	0x34,           //       (GLOBAL)PHYSICAL_MINIMUM    0
	0x46, 0x00, 0x00, //     (GLOBAL)PHYSICAL_MAXIMUM    unset (build-only)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //108 109
	0x46, 0x00, 0x00,   // (GLOBAL) PHYSICAL_MAXIMUM   unset (build-only)
	0x09, 0x31,     //       (LOCAL)USAGE              0x00010031 Y(Dynamic Value)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0xC0,           // (MAIN)   END_COLLECTION     Logical

	0x05, 0x0D,     // (GLOBAL) USAGE_PAGE         0x000D Digitizer Device Page
	0x09, 0x22,     //     (LOCAL)USAGE              0x000D0022 Finger(Logical Collection)
	0xA1, 0x02,     //     (MAIN)COLLECTION         0x02 Logical(Usage = 0x000D0022: Page = Digitizer Device Page, Usage = Finger, Type = Logical Collection)
	0x09, 0x42,     //       (LOCAL)USAGE              0x000D0042 Tip Switch(Momentary Control)
	0x25, 0x01,     //       (GLOBAL)LOGICAL_MAXIMUM    0x01 (1)
	0x75, 0x01,     //       (GLOBAL)REPORT_SIZE        0x01 (1) Number of bits per field
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 1 bit) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x95, 0x07,     //       (GLOBAL)REPORT_COUNT       0x07 (7) padding bits
	0x81, 0x03,     //       (MAIN)INPUT                Constant padding
	0x75, 0x08,     //       (GLOBAL)REPORT_SIZE        0x08 (8) Number of bits per field
	0x95, 0x01,     //       (GLOBAL)REPORT_COUNT       0x01 (1) Number of fields
	0x09, 0x51,     //       (LOCAL)USAGE              0x000D0051 Contact Identifier(Dynamic Value)
	0x25, 0x09,     //       (GLOBAL)LOGICAL_MAXIMUM    0x09 (9)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 8 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x05, 0x01,     //       (GLOBAL)USAGE_PAGE         0x0001 Generic Desktop Page
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //99 100
	0x75, 0x10,     //       (GLOBAL)REPORT_SIZE        0x10 (16) Number of bits per field
	0x55, 0x00,     //       (GLOBAL)UNIT_EXPONENT       0 (build-only)
	0x65, 0x00,     //       (GLOBAL)UNIT                None (unmeasured)
	0x09, 0x30,     //       (LOCAL)USAGE              0x00010030 X(Dynamic Value)
	0x34,           //       (GLOBAL)PHYSICAL_MINIMUM    0
	0x46, 0x00, 0x00, //     (GLOBAL)PHYSICAL_MAXIMUM    unset (build-only)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //108 109
	0x46, 0x00, 0x00,   // (GLOBAL) PHYSICAL_MAXIMUM   unset (build-only)
	0x09, 0x31,     //       (LOCAL)USAGE              0x00010031 Y(Dynamic Value)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0xC0,           // (MAIN)   END_COLLECTION     Logical

	0x05, 0x0D,     // (GLOBAL) USAGE_PAGE         0x000D Digitizer Device Page
	0x09, 0x22,     //     (LOCAL)USAGE              0x000D0022 Finger(Logical Collection)
	0xA1, 0x02,     //     (MAIN)COLLECTION         0x02 Logical(Usage = 0x000D0022: Page = Digitizer Device Page, Usage = Finger, Type = Logical Collection)
	0x09, 0x42,     //       (LOCAL)USAGE              0x000D0042 Tip Switch(Momentary Control)
	0x25, 0x01,     //       (GLOBAL)LOGICAL_MAXIMUM    0x01 (1)
	0x75, 0x01,     //       (GLOBAL)REPORT_SIZE        0x01 (1) Number of bits per field
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 1 bit) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x95, 0x07,     //       (GLOBAL)REPORT_COUNT       0x07 (7) padding bits
	0x81, 0x03,     //       (MAIN)INPUT                Constant padding
	0x75, 0x08,     //       (GLOBAL)REPORT_SIZE        0x08 (8) Number of bits per field
	0x95, 0x01,     //       (GLOBAL)REPORT_COUNT       0x01 (1) Number of fields
	0x09, 0x51,     //       (LOCAL)USAGE              0x000D0051 Contact Identifier(Dynamic Value)
	0x25, 0x09,     //       (GLOBAL)LOGICAL_MAXIMUM    0x09 (9)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 8 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x05, 0x01,     //       (GLOBAL)USAGE_PAGE         0x0001 Generic Desktop Page
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //99 100
	0x75, 0x10,     //       (GLOBAL)REPORT_SIZE        0x10 (16) Number of bits per field
	0x55, 0x00,     //       (GLOBAL)UNIT_EXPONENT       0 (build-only)
	0x65, 0x00,     //       (GLOBAL)UNIT                None (unmeasured)
	0x09, 0x30,     //       (LOCAL)USAGE              0x00010030 X(Dynamic Value)
	0x34,           //       (GLOBAL)PHYSICAL_MINIMUM    0
	0x46, 0x00, 0x00, //     (GLOBAL)PHYSICAL_MAXIMUM    unset (build-only)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //108 109
	0x46, 0x00, 0x00,   // (GLOBAL) PHYSICAL_MAXIMUM   unset (build-only)
	0x09, 0x31,     //       (LOCAL)USAGE              0x00010031 Y(Dynamic Value)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0xC0,           // (MAIN)   END_COLLECTION     Logical

	0x05, 0x0D,     // (GLOBAL) USAGE_PAGE         0x000D Digitizer Device Page
	0x09, 0x22,     //     (LOCAL)USAGE              0x000D0022 Finger(Logical Collection)
	0xA1, 0x02,     //     (MAIN)COLLECTION         0x02 Logical(Usage = 0x000D0022: Page = Digitizer Device Page, Usage = Finger, Type = Logical Collection)
	0x09, 0x42,     //       (LOCAL)USAGE              0x000D0042 Tip Switch(Momentary Control)
	0x25, 0x01,     //       (GLOBAL)LOGICAL_MAXIMUM    0x01 (1)
	0x75, 0x01,     //       (GLOBAL)REPORT_SIZE        0x01 (1) Number of bits per field
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 1 bit) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x95, 0x07,     //       (GLOBAL)REPORT_COUNT       0x07 (7) padding bits
	0x81, 0x03,     //       (MAIN)INPUT                Constant padding
	0x75, 0x08,     //       (GLOBAL)REPORT_SIZE        0x08 (8) Number of bits per field
	0x95, 0x01,     //       (GLOBAL)REPORT_COUNT       0x01 (1) Number of fields
	0x09, 0x51,     //       (LOCAL)USAGE              0x000D0051 Contact Identifier(Dynamic Value)
	0x25, 0x09,     //       (GLOBAL)LOGICAL_MAXIMUM    0x09 (9)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 8 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x05, 0x01,     //       (GLOBAL)USAGE_PAGE         0x0001 Generic Desktop Page
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //99 100
	0x75, 0x10,     //       (GLOBAL)REPORT_SIZE        0x10 (16) Number of bits per field
	0x55, 0x00,     //       (GLOBAL)UNIT_EXPONENT       0 (build-only)
	0x65, 0x00,     //       (GLOBAL)UNIT                None (unmeasured)
	0x09, 0x30,     //       (LOCAL)USAGE              0x00010030 X(Dynamic Value)
	0x34,           //       (GLOBAL)PHYSICAL_MINIMUM    0
	0x46, 0x00, 0x00, //     (GLOBAL)PHYSICAL_MAXIMUM    unset (build-only)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //108 109
	0x46, 0x00, 0x00,   // (GLOBAL) PHYSICAL_MAXIMUM   unset (build-only)
	0x09, 0x31,     //       (LOCAL)USAGE              0x00010031 Y(Dynamic Value)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0xC0,           // (MAIN)   END_COLLECTION     Logical

	0x05, 0x0D,     // (GLOBAL) USAGE_PAGE         0x000D Digitizer Device Page
	0x09, 0x22,     //     (LOCAL)USAGE              0x000D0022 Finger(Logical Collection)
	0xA1, 0x02,     //     (MAIN)COLLECTION         0x02 Logical(Usage = 0x000D0022: Page = Digitizer Device Page, Usage = Finger, Type = Logical Collection)
	0x09, 0x42,     //       (LOCAL)USAGE              0x000D0042 Tip Switch(Momentary Control)
	0x25, 0x01,     //       (GLOBAL)LOGICAL_MAXIMUM    0x01 (1)
	0x75, 0x01,     //       (GLOBAL)REPORT_SIZE        0x01 (1) Number of bits per field
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 1 bit) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x95, 0x07,     //       (GLOBAL)REPORT_COUNT       0x07 (7) padding bits
	0x81, 0x03,     //       (MAIN)INPUT                Constant padding
	0x75, 0x08,     //       (GLOBAL)REPORT_SIZE        0x08 (8) Number of bits per field
	0x95, 0x01,     //       (GLOBAL)REPORT_COUNT       0x01 (1) Number of fields
	0x09, 0x51,     //       (LOCAL)USAGE              0x000D0051 Contact Identifier(Dynamic Value)
	0x25, 0x09,     //       (GLOBAL)LOGICAL_MAXIMUM    0x09 (9)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 8 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x05, 0x01,     //       (GLOBAL)USAGE_PAGE         0x0001 Generic Desktop Page
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //99 100
	0x75, 0x10,     //       (GLOBAL)REPORT_SIZE        0x10 (16) Number of bits per field
	0x55, 0x00,     //       (GLOBAL)UNIT_EXPONENT       0 (build-only)
	0x65, 0x00,     //       (GLOBAL)UNIT                None (unmeasured)
	0x09, 0x30,     //       (LOCAL)USAGE              0x00010030 X(Dynamic Value)
	0x34,           //       (GLOBAL)PHYSICAL_MINIMUM    0
	0x46, 0x00, 0x00, //     (GLOBAL)PHYSICAL_MAXIMUM    unset (build-only)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //108 109
	0x46, 0x00, 0x00,   // (GLOBAL) PHYSICAL_MAXIMUM   unset (build-only)
	0x09, 0x31,     //       (LOCAL)USAGE              0x00010031 Y(Dynamic Value)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0xC0,           // (MAIN)   END_COLLECTION     Logical

	0x05, 0x0D,     // (GLOBAL) USAGE_PAGE         0x000D Digitizer Device Page
	0x09, 0x22,     //     (LOCAL)USAGE              0x000D0022 Finger(Logical Collection)
	0xA1, 0x02,     //     (MAIN)COLLECTION         0x02 Logical(Usage = 0x000D0022: Page = Digitizer Device Page, Usage = Finger, Type = Logical Collection)
	0x09, 0x42,     //       (LOCAL)USAGE              0x000D0042 Tip Switch(Momentary Control)
	0x25, 0x01,     //       (GLOBAL)LOGICAL_MAXIMUM    0x01 (1)
	0x75, 0x01,     //       (GLOBAL)REPORT_SIZE        0x01 (1) Number of bits per field
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 1 bit) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x95, 0x07,     //       (GLOBAL)REPORT_COUNT       0x07 (7) padding bits
	0x81, 0x03,     //       (MAIN)INPUT                Constant padding
	0x75, 0x08,     //       (GLOBAL)REPORT_SIZE        0x08 (8) Number of bits per field
	0x95, 0x01,     //       (GLOBAL)REPORT_COUNT       0x01 (1) Number of fields
	0x09, 0x51,     //       (LOCAL)USAGE              0x000D0051 Contact Identifier(Dynamic Value)
	0x25, 0x09,     //       (GLOBAL)LOGICAL_MAXIMUM    0x09 (9)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 8 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x05, 0x01,     //       (GLOBAL)USAGE_PAGE         0x0001 Generic Desktop Page
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //99 100
	0x75, 0x10,     //       (GLOBAL)REPORT_SIZE        0x10 (16) Number of bits per field
	0x55, 0x00,     //       (GLOBAL)UNIT_EXPONENT       0 (build-only)
	0x65, 0x00,     //       (GLOBAL)UNIT                None (unmeasured)
	0x09, 0x30,     //       (LOCAL)USAGE              0x00010030 X(Dynamic Value)
	0x34,           //       (GLOBAL)PHYSICAL_MINIMUM    0
	0x46, 0x00, 0x00, //     (GLOBAL)PHYSICAL_MAXIMUM    unset (build-only)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //108 109
	0x46, 0x00, 0x00,   // (GLOBAL) PHYSICAL_MAXIMUM   unset (build-only)
	0x09, 0x31,     //       (LOCAL)USAGE              0x00010031 Y(Dynamic Value)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0xC0,           // (MAIN)   END_COLLECTION     Logical

	0x05, 0x0D,     // (GLOBAL) USAGE_PAGE         0x000D Digitizer Device Page
	0x09, 0x22,     //     (LOCAL)USAGE              0x000D0022 Finger(Logical Collection)
	0xA1, 0x02,     //     (MAIN)COLLECTION         0x02 Logical(Usage = 0x000D0022: Page = Digitizer Device Page, Usage = Finger, Type = Logical Collection)
	0x09, 0x42,     //       (LOCAL)USAGE              0x000D0042 Tip Switch(Momentary Control)
	0x25, 0x01,     //       (GLOBAL)LOGICAL_MAXIMUM    0x01 (1)
	0x75, 0x01,     //       (GLOBAL)REPORT_SIZE        0x01 (1) Number of bits per field
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 1 bit) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x95, 0x07,     //       (GLOBAL)REPORT_COUNT       0x07 (7) padding bits
	0x81, 0x03,     //       (MAIN)INPUT                Constant padding
	0x75, 0x08,     //       (GLOBAL)REPORT_SIZE        0x08 (8) Number of bits per field
	0x95, 0x01,     //       (GLOBAL)REPORT_COUNT       0x01 (1) Number of fields
	0x09, 0x51,     //       (LOCAL)USAGE              0x000D0051 Contact Identifier(Dynamic Value)
	0x25, 0x09,     //       (GLOBAL)LOGICAL_MAXIMUM    0x09 (9)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 8 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x05, 0x01,     //       (GLOBAL)USAGE_PAGE         0x0001 Generic Desktop Page
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //99 100
	0x75, 0x10,     //       (GLOBAL)REPORT_SIZE        0x10 (16) Number of bits per field
	0x55, 0x00,     //       (GLOBAL)UNIT_EXPONENT       0 (build-only)
	0x65, 0x00,     //       (GLOBAL)UNIT                None (unmeasured)
	0x09, 0x30,     //       (LOCAL)USAGE              0x00010030 X(Dynamic Value)
	0x34,           //       (GLOBAL)PHYSICAL_MINIMUM    0
	0x46, 0x00, 0x00, //     (GLOBAL)PHYSICAL_MAXIMUM    unset (build-only)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x26, 0xFF, 0x0F,   // (GLOBAL) LOGICAL_MAXIMUM    4095    //108 109
	0x46, 0x00, 0x00,   // (GLOBAL) PHYSICAL_MAXIMUM   unset (build-only)
	0x09, 0x31,     //       (LOCAL)USAGE              0x00010031 Y(Dynamic Value)
	0x81, 0x02,     //       (MAIN)INPUT              0x00000002 (1 field x 16 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0xC0,           // (MAIN)   END_COLLECTION     Logical

	0x05, 0x0D,     // (GLOBAL) USAGE_PAGE         0x000D Digitizer Device Page
	0x55, 0x0C,     //     (GLOBAL)UNIT_EXPONENT      -4 (100 microseconds)
	0x66, 0x01, 0x10, //   (GLOBAL)UNIT               Seconds
	0x47, 0xFF, 0xFF, 0x00, 0x00, // PHYSICAL_MAXIMUM 65535
	0x27, 0xFF, 0xFF, 0x00, 0x00, // LOGICAL_MAXIMUM  65535
	0x75, 0x10,     //     (GLOBAL)REPORT_SIZE        16
	0x95, 0x01,     //     (GLOBAL)REPORT_COUNT       1
	0x09, 0x56,     //     (LOCAL)USAGE               Scan Time
	0x81, 0x02,     //     (MAIN)INPUT                Data,Var,Abs
	0x55, 0x00,     //     (GLOBAL)UNIT_EXPONENT      0
	0x65, 0x00,     //     (GLOBAL)UNIT               None
	0x09, 0x54,     //     (LOCAL)USAGE              0x000D0054 Contact Count(Dynamic Value)
	0x75, 0x08,     //     (GLOBAL)REPORT_SIZE        0x08 (8) Number of bits per field
	0x25, 0x0A,     //     (GLOBAL)LOGICAL_MAXIMUM    0x0A (10)
	0x81, 0x02,     //     (MAIN)INPUT              0x00000002 (1 field x 8 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0x09, 0x55,     //     (LOCAL)USAGE              0x000D0055 Contact Count Maximum(Static Value)
	0xB1, 0x02,     //     (MAIN)FEATURE            0x00000002 (1 field x 8 bits) 0 = Data 1 = Variable 0 = Absolute 0 = NoWrap 0 = Linear 0 = PrefState 0 = NoNull 0 = NonVolatile 0 = Bitmap
	0xC0,           // (MAIN)   END_COLLECTION     Application

};

featureReport54_t features = { 0x54,10 };
//
// This is the default HID descriptor returned by the mini driver
// in response to IOCTL_HID_GET_DEVICE_DESCRIPTOR. The size
// of report descriptor is currently the size of G_DefaultReportDescriptor.
//

HID_DESCRIPTOR              G_DefaultHidDescriptor = {
	0x09,   // length of HID descriptor
	0x21,   // descriptor type == HID  0x21
	0x0100, // hid spec release
	0x00,   // country code == Not Specified
	0x01,   // number of HID class descriptors
	{                                       //DescriptorList[0]
		0x22,                               //report descriptor type 0x22
		sizeof(G_DefaultReportDescriptor)   //total length of report descriptor
	}
};

NTSTATUS
DriverEntry(
	_In_  PDRIVER_OBJECT    DriverObject,
	_In_  PUNICODE_STRING   RegistryPath
)
/*++

Routine Description:
	DriverEntry initializes the driver and is the first routine called by the
	system after the driver is loaded. DriverEntry specifies the other entry
	points in the function driver, such as EvtDevice and DriverUnload.

Parameters Description:

	DriverObject - represents the instance of the function driver that is loaded
	into memory. DriverEntry must initialize members of DriverObject before it
	returns to the caller. DriverObject is allocated by the system before the
	driver is loaded, and it is released by the system after the system unloads
	the function driver from memory.

	RegistryPath - represents the driver specific path in the Registry.
	The function driver can use the path to store driver related data between
	reboots. The path does not store hardware instance specific data.

Return Value:

	STATUS_SUCCESS, or another status value for which NT_SUCCESS(status) equals
					TRUE if successful,

	STATUS_UNSUCCESSFUL, or another status for which NT_SUCCESS(status) equals
					FALSE otherwise.

--*/
{
	WDF_DRIVER_CONFIG       config;
	WDF_OBJECT_ATTRIBUTES driverAttributes;
	NTSTATUS                status;

#ifdef _KERNEL_MODE
	//
	// Opt-in to using non-executable pool memory on Windows 8 and later.
	// https://msdn.microsoft.com/en-us/library/windows/hardware/hh920402(v=vs.85).aspx
	//
	ExInitializeDriverRuntime(DrvRtPoolNxOptIn);
#endif

	TapInit();
	WDF_DRIVER_CONFIG_INIT(&config, EvtDeviceAdd);

	WDF_OBJECT_ATTRIBUTES_INIT(&driverAttributes);
	driverAttributes.EvtCleanupCallback = EvtDriverCleanup;

	status = WdfDriverCreate(DriverObject,
		RegistryPath,
		&driverAttributes,
		&config,
		WDF_NO_HANDLE);
	if (!NT_SUCCESS(status)) {

		goto Exit;
	}
Exit:
	return status;
}
VOID
EvtDriverCleanup(
	_In_ WDFOBJECT Object
)
{
	UNREFERENCED_PARAMETER(Object);
}
NTSTATUS
EvtDeviceAdd(
	_In_  WDFDRIVER         Driver,
	_Inout_ PWDFDEVICE_INIT DeviceInit
)
/*++
Routine Description:

	EvtDeviceAdd is called by the framework in response to AddDevice
	call from the PnP manager. We create and initialize a device object to
	represent a new instance of the device.

Arguments:

	Driver - Handle to a framework driver object created in DriverEntry

	DeviceInit - Pointer to a framework-allocated WDFDEVICE_INIT structure.

Return Value:

	NTSTATUS

--*/
{
	NTSTATUS                status;
	WDF_OBJECT_ATTRIBUTES   deviceAttributes;
	WDFDEVICE               device;
	PDEVICE_CONTEXT         deviceContext;
	PHID_DEVICE_ATTRIBUTES  hidAttributes;
	UNREFERENCED_PARAMETER(Driver);

	WDF_PNPPOWER_EVENT_CALLBACKS pnpCallbacks;
	WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnpCallbacks);

	pnpCallbacks.EvtDevicePrepareHardware = OnPrepareHardware;
	pnpCallbacks.EvtDeviceReleaseHardware = OnReleaseHardware;
	pnpCallbacks.EvtDeviceD0EntryPostInterruptsEnabled = OnD0Entry;
	pnpCallbacks.EvtDeviceSurpriseRemoval = OnTouchSurprise;
	pnpCallbacks.EvtDeviceD0ExitPreInterruptsDisabled = OnD0Exit;


	//
	// Mark ourselves as a filter, which also relinquishes power policy ownership
	//
	WdfFdoInitSetFilter(DeviceInit);
	/* Only exact observational TOP is shared with the battery frontend. */
	N976nClockShareRegister(DeviceInit);

	WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnpCallbacks);

	WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(
		&deviceAttributes,
		DEVICE_CONTEXT);

	status = WdfDeviceCreate(&DeviceInit,
		&deviceAttributes,
		&device);
	if (!NT_SUCCESS(status)) {
		return status;
	}

	deviceContext = GetDeviceContext(device);
	deviceContext->Device = device;
	deviceContext->DeviceData = 0;
	deviceContext->SpbController = WDF_NO_HANDLE;
	deviceContext->Interrupt = WDF_NO_HANDLE;
	deviceContext->InputStopping = TRUE;

	WDF_OBJECT_ATTRIBUTES_INIT(&deviceAttributes);
	deviceAttributes.ParentObject = device;
	status = WdfWaitLockCreate(
		&deviceAttributes,
		&deviceContext->InputLock);
	if (!NT_SUCCESS(status)) {
		return status;
	}

	status = WdfWaitLockCreate(&deviceAttributes, &deviceContext->RemovalLock);
	if (!NT_SUCCESS(status)) {
		return status;
	}

	{
		WDF_TIMER_CONFIG       holdTimerConfig;
		WDF_OBJECT_ATTRIBUTES  holdTimerAttributes;

		// Passive: the callback takes InputLock (a wait lock). One-shot, re-armed by the callback.
		WDF_TIMER_CONFIG_INIT(&holdTimerConfig, TouchHoldTimerFunc);
		holdTimerConfig.AutomaticSerialization = FALSE;
		WDF_OBJECT_ATTRIBUTES_INIT(&holdTimerAttributes);
		holdTimerAttributes.ParentObject = device;
		holdTimerAttributes.ExecutionLevel = WdfExecutionLevelPassive;
		deviceContext->HoldTimerArmed = 0;
		deviceContext->HoldRepeatCount = 0;
		status = WdfTimerCreate(
			&holdTimerConfig,
			&holdTimerAttributes,
			&deviceContext->HoldTimer);
		if (!NT_SUCCESS(status)) {
			return status;
		}
	}


	hidAttributes = &deviceContext->HidDeviceAttributes;
	RtlZeroMemory(hidAttributes, sizeof(HID_DEVICE_ATTRIBUTES));
	hidAttributes->Size = sizeof(HID_DEVICE_ATTRIBUTES);
	hidAttributes->VendorID = HIDMINI_VID;
	hidAttributes->ProductID = HIDMINI_PID;
	hidAttributes->VersionNumber = HIDMINI_VERSION;

	status = QueueCreate(device,
		&deviceContext->DefaultQueue);
	if (!NT_SUCCESS(status)) {
		return status;
	}

	status = ManualQueueCreate(device,
		&deviceContext->ManualQueue);
	if (!NT_SUCCESS(status)) {
		return status;
	}

	//
	// Use default "HID Descriptor" (hardcoded). We will set the
	// wReportLength memeber of HID descriptor when we read the
	// the report descriptor either from registry or the hard-coded
	// one.
	//
	deviceContext->HidDescriptor = G_DefaultHidDescriptor;

    /* SEC72 physically confirmed the identity12-bit portrait projection.
     * This demo's descriptor is fixed; stale reference registry axis overrides
     * are not a source of N976N coordinate calibration. */
	XMax = S6SY761_COORDINATE_MAX;
	YMax = S6SY761_COORDINATE_MAX;

	for (ULONG contact = 0; contact < S6SY761_MAX_CONTACTS; contact++)
	{
		const ULONG descriptorOffset = 58 * contact;

		G_DefaultReportDescriptor[40 + descriptorOffset] = XMax & 0xFF;
		G_DefaultReportDescriptor[41 + descriptorOffset] = (XMax >> 8) & 0x0F;
		G_DefaultReportDescriptor[57 + descriptorOffset] = YMax & 0xFF;
		G_DefaultReportDescriptor[58 + descriptorOffset] = (YMax >> 8) & 0x0F;
	}

	deviceContext->ReportDescriptor = G_DefaultReportDescriptor;
	status = STATUS_SUCCESS;
	RecordStartValues(device, 1, status);

	return status;
}

NTSTATUS
PowerSettingCallback(
	_In_ LPCGUID SettingGuid,
	_In_ PVOID Value,
	_In_ ULONG ValueLength,
	_Inout_opt_ PVOID Context
)
{
	NTSTATUS status = STATUS_SUCCESS;
	PDEVICE_CONTEXT devContext = NULL;
	UNREFERENCED_PARAMETER(SettingGuid);
	UNREFERENCED_PARAMETER(ValueLength);
	UNREFERENCED_PARAMETER(Value);

	DbgPrint("PowerSettingsCallback");

	if (Context == NULL)
	{
		DbgPrint(
			"TchPowerSettingCallback: Context is NULL"
		);

		status = STATUS_INVALID_DEVICE_REQUEST;
		goto exit;
	}

	devContext = (PDEVICE_CONTEXT)Context;
	

exit:
	return status;
}

static BOOLEAN SensorDescriptor(PCM_PARTIAL_RESOURCE_DESCRIPTOR raw,
                                PCM_PARTIAL_RESOURCE_DESCRIPTOR translated)
{
    const USHORT excluded=CM_RESOURCE_INTERRUPT_LATCHED|CM_RESOURCE_INTERRUPT_MESSAGE;
    return raw && translated && raw->Type==CmResourceTypeInterrupt &&
           translated->Type==CmResourceTypeInterrupt &&
           raw->ShareDisposition==CmResourceShareDeviceExclusive &&
           translated->ShareDisposition==CmResourceShareDeviceExclusive &&
           !(raw->Flags&excluded) && !(translated->Flags&excluded) &&
           (translated->Flags&CM_RESOURCE_INTERRUPT_SECONDARY_INTERRUPT)!=0;
}

NTSTATUS
OnPrepareHardware(WDFDEVICE Device,WDFCMRESLIST Raw,WDFCMRESLIST Translated)
{
    PDEVICE_CONTEXT C=GetDeviceContext(Device);
    PCM_PARTIAL_RESOURCE_DESCRIPTOR raw,translated;
    WDF_INTERRUPT_CONFIG irq;
    NTSTATUS S;
    if(WdfCmResourceListGetCount(Raw)!=N976N_IRQ_RESOURCE_COUNT ||
       WdfCmResourceListGetCount(Translated)!=N976N_IRQ_RESOURCE_COUNT)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    raw=WdfCmResourceListGetDescriptor(Raw,N976N_SENSOR_IRQ_INDEX);
    translated=WdfCmResourceListGetDescriptor(Translated,N976N_SENSOR_IRQ_INDEX);
    if(!SensorDescriptor(raw,translated))return STATUS_DEVICE_CONFIGURATION_ERROR;
    S=N976nPinOpen(Device,&C->Runtime.Pin);
    if(!NT_SUCCESS(S))return S;
    S=N976nDemoPrepare(&C->Runtime,Device,Raw,Translated);
    N976nDemoRecord(&C->Runtime);
    if(!NT_SUCCESS(S))return S;
    S=N976nBusIrqPrepare(Device,Raw,Translated,N976N_HSI_IRQ_INDEX,&C->Runtime);
    if(!NT_SUCCESS(S))return S;
    WDF_INTERRUPT_CONFIG_INIT(&irq,OnSensorIrq,NULL);
    irq.InterruptRaw=raw;
    irq.InterruptTranslated=translated;
    irq.PassiveHandling=TRUE;
    irq.AutomaticSerialization=FALSE;
    return WdfInterruptCreate(Device,&irq,WDF_NO_OBJECT_ATTRIBUTES,&C->Interrupt);
}

/* Surprise-removal can overlap the PnP/power callbacks. Publish the narrow
 * interval in which cancellation can touch a connected primary interrupt.
 * Neither interrupt callback takes this passive lock. */
static BOOLEAN SetIrqAccess(PDEVICE_CONTEXT C,BOOLEAN Enable)
{
    WdfWaitLockAcquire(C->RemovalLock,NULL);
    C->IrqsAccessible=Enable && !ReadAcquire(&C->Runtime.SurpriseLost);
    BOOLEAN enabled=C->IrqsAccessible;
    WdfWaitLockRelease(C->RemovalLock);
    return enabled;
}

VOID OnTouchSurprise(WDFDEVICE Device)
{
    PDEVICE_CONTEXT C=GetDeviceContext(Device);
    InterlockedExchange(&C->Runtime.SurpriseLost,1);
    InterlockedExchange(&C->SensorArmed,0);
    InterlockedExchange(&C->Runtime.StopRequested,1);
    WdfWaitLockAcquire(C->RemovalLock,NULL);
    if(C->IrqsAccessible){
        N976nBusIrqCancel(&C->Runtime);
        C->SurpriseMaskStatus=N976nPinSetGate(&C->Runtime.Pin,N976nTouchPinFault);
    }
    WdfWaitLockRelease(C->RemovalLock);
}

NTSTATUS
OnReleaseHardware(WDFDEVICE Device,WDFCMRESLIST Translated)
{
    PDEVICE_CONTEXT C=GetDeviceContext(Device);
    UNREFERENCED_PARAMETER(Translated);
    InterlockedExchange(&C->SensorArmed,0);
    InterlockedExchange(&C->Runtime.StopRequested,1);
    (void)SetIrqAccess(C,FALSE);
    /* A Prepare-created interrupt is disconnected here; KMDF deletes it. */
    C->Interrupt=NULL;
    (void)WdfTimerStop(C->HoldTimer,TRUE);
    TouchStopInput(C);
    N976nBusIrqRelease(&C->Runtime);
    if(C->Runtime.Claimed){
        if(C->Runtime.SurpriseLost)C->Runtime.Quarantined=1;
        N976nDemoCallback(&C->Runtime,N976nLifeReleaseHardware);
        N976nDemoRelease(&C->Runtime);
    }
    N976nPinClose(&C->Runtime.Pin);
    return STATUS_SUCCESS;
}

NTSTATUS
OnD0Entry(WDFDEVICE Device,WDF_POWER_DEVICE_STATE Previous)
{
    PDEVICE_CONTEXT C=GetDeviceContext(Device);
    NTSTATUS S;
    UNREFERENCED_PARAMETER(Previous);
    if(C->Runtime.SurpriseLost)return STATUS_DEVICE_REMOVED;
    S=N976nPinBegin(&C->Runtime.Pin);
    if(!NT_SUCCESS(S))return S;
    if(!SetIrqAccess(C,TRUE))return STATUS_DEVICE_REMOVED;
    N976nDemoCallback(&C->Runtime,N976nLifeD0Entry);
    S=N976nDemoStart(&C->Runtime);
    if(!NT_SUCCESS(S)){
        N976nDemoCallback(&C->Runtime,N976nLifeStartFailure);
        N976nBusIrqAllowCleanup(&C->Runtime);
        (void)N976nDemoStop(&C->Runtime);N976nDemoRecord(&C->Runtime);
        (void)SetIrqAccess(C,FALSE);
        return S;
    }
    WdfWaitLockAcquire(C->InputLock,NULL);
    if(C->InputDrainActive!=0){
        WdfWaitLockRelease(C->InputLock);
        C->Runtime.Status=STATUS_DEVICE_BUSY;C->Runtime.Stage=90;
        N976nDemoCallback(&C->Runtime,N976nLifeInputBusy);
        N976nBusIrqAllowCleanup(&C->Runtime);
        (void)N976nDemoStop(&C->Runtime);N976nDemoRecord(&C->Runtime);
        (void)SetIrqAccess(C,FALSE);
        return STATUS_DEVICE_BUSY;
    }
    TouchResetInputStateLocked(C);
    C->InputStopping=FALSE;
    WdfWaitLockRelease(C->InputLock);
    WdfIoQueueStart(C->ManualQueue);
    N976nDemoRecord(&C->Runtime);
    C->EmptyLowStreak=0;
    C->Started=TRUE;
    LONG64 armTicket=TraceIrqEvent(TraceArmEnter,0,0,C->Runtime.Pin.Generation,0);
    InterlockedExchange(&C->SensorArmed,1);
    S=N976nPinSetGate(&C->Runtime.Pin,N976nTouchPinArm);
    TraceIrqEvent(TraceArmExit,armTicket,S,C->Runtime.Pin.Generation,0);
    if(!NT_SUCCESS(S)){
        InterlockedExchange(&C->SensorArmed,0);
        (void)OnD0Exit(Device,WdfPowerDeviceD3);
    } else {
        RecordSuccessfulTouchStart(&C->Runtime.Handoff);
    }
    return S;
}
NTSTATUS
OnD0Exit(WDFDEVICE Device,WDF_POWER_DEVICE_STATE Target)
{
    PDEVICE_CONTEXT C=GetDeviceContext(Device);
    NTSTATUS S,masked;
    UNREFERENCED_PARAMETER(Target);
    if(!C->Started)return STATUS_SUCCESS;
    InterlockedExchange(&C->SensorArmed,0);
    masked=N976nPinSetGate(&C->Runtime.Pin,N976nTouchPinDisarm);
    /* Each sensor delivery owns one bounded batch. Permit an already
     * running transfer to retire naturally, with its direct IRQ still online.
     * Do not hold any provider or bus lock while joining this passive ISR.
     * Surprise removal separately cancels immediately. */
    WdfInterruptAcquireLock(C->Interrupt);
    WdfInterruptReleaseLock(C->Interrupt);
    InterlockedExchange(&C->Runtime.StopRequested,1);
    N976nBusIrqCancel(&C->Runtime);
    C->PinMaskStatus=masked;
    if(!NT_SUCCESS(masked)||C->Runtime.SurpriseLost)C->Runtime.Quarantined=1;
    N976nBusIrqAllowCleanup(&C->Runtime);
    N976nDemoCallback(&C->Runtime,N976nLifeD0Exit);
    /* Stop report producers before draining/cancelling HID requests. */
    WdfWaitLockAcquire(C->InputLock,NULL);
    C->InputStopping=TRUE;
    WdfWaitLockRelease(C->InputLock);
    (void)WdfTimerStop(C->HoldTimer,TRUE);
    InterlockedExchange(&C->HoldTimerArmed,0);
    WdfIoQueuePurgeSynchronously(C->ManualQueue);
    TouchStopInput(C);
    S=N976nDemoStop(&C->Runtime);
    C->Started=FALSE;
    (void)SetIrqAccess(C,FALSE);
    N976nDemoRecord(&C->Runtime);
    return S;
}
static VOID InhibitSensor(PDEVICE_CONTEXT C)
{
    InterlockedExchange(&C->SensorArmed,0);
    C->PinMaskStatus=N976nPinSetGate(&C->Runtime.Pin,N976nTouchPinFault);
    if(!NT_SUCCESS(C->PinMaskStatus) && !ReadAcquire(&C->Runtime.SurpriseLost))
        WdfDeviceSetFailed(C->Device,WdfDeviceFailedNoRestart);
}

static BOOLEAN
N976nServiceTouchEvents(PDEVICE_CONTEXT C,ULONGLONG IsrTicket,ULONG Message)
{
    BOOLEAN Queued=FALSE,Active=FALSE,Deferred=FALSE;
    ULONG Remaining=0,I;
    NTSTATUS Status=STATUS_SUCCESS;
    BOOLEAN asserted=FALSE, progressed=FALSE;
    TAP_FLOW_CONTACT trace={0};
    TapCount(TapAccepted);
    trace.IsrTicket=IsrTicket;
    trace.Message=Message;
    if(C->Runtime.StopRequested||C->Runtime.Stage!=29)return FALSE;
    /* Samsung: one READ_ONE, then one fixed READ_ALL of<=30 packets.
     * No subsequent remaining value extends this callback's owned batch. */
    do {
        N976N_Y771_EVENT Event;N976N_Y771_RESULT Result;ULONG Count=1;BOOLEAN Ready=FALSE;
        Status=N976nDemoEventReady(&C->Runtime,&Ready);
        if(!NT_SUCCESS(Status)||!Ready)break;
        asserted=TRUE;
        TapCount(TapReady);
        TapCount(TapOneBegin);
        trace.OneStartQpc=TapNow();
        Status=N976nDemoReadEvent(&C->Runtime,C->Runtime.EventBatch[0]);
        trace.OneDoneQpc=TapNow();
        InterlockedExchange64(&TapFlow.LastOneStatus,(ULONG)Status);
        if(NT_SUCCESS(Status))TapCount(TapOneOk);
        if(!NT_SUCCESS(Status)){
            if(C->Runtime.FirstRead.GapPending){
                TouchQueueAllUpReport(C);
                C->Runtime.FirstRead.GapPending=0;
                RtlZeroMemory(C->Runtime.EventBatch,sizeof(C->Runtime.EventBatch));
                Deferred=TRUE;
            }
            break;
        }
        if(C->Runtime.Lifecycle.Recovery.GapPending){
            TouchQueueAllUpReport(C);
            C->Runtime.Lifecycle.Recovery.GapPending=0;
            break;
        }
        Result=N976nY771DecodeEvent(C->Runtime.EventBatch[0],16,&Event);
        if(Result<0){Status=STATUS_DEVICE_DATA_ERROR;break;}
        if(Result==N976nY771Empty)break;
        Remaining=Event.Remaining;C->Runtime.Lifecycle.Service.LastRemaining=Remaining;
        if(Remaining==31){
            /* Samsung queue overflow: one checked clear, no tail or first
             * packet delivery. Failure keeps the existing fatal-stop path. */
            Status=N976nDemoClearEvents(&C->Runtime);
            if(!NT_SUCCESS(Status))break;
            TouchQueueAllUpReport(C);Remaining=0;
            break;
        }
        Count+=Remaining;C->Runtime.Lifecycle.Service.LastCount=Count;
        if(Remaining){
            TapCount(TapTailBegin);
            trace.TailStartQpc=TapNow();
            Status=N976nDemoReadTail(&C->Runtime,Remaining);
            trace.TailDoneQpc=TapNow();
            InterlockedExchange64(&TapFlow.LastTailStatus,(ULONG)Status);
            if(NT_SUCCESS(Status))TapCount(TapTailOk);
            if(!NT_SUCCESS(Status)){
                if(C->Runtime.Lifecycle.Tail.GapPending){
                    /* Explicit disposition, not successful transport. No packet
                     * from this batch reaches HID or is replayed on the bus. */
                    TouchQueueAllUpReport(C);
                    RtlZeroMemory(C->Runtime.EventBatch,sizeof(C->Runtime.EventBatch));
                    C->Runtime.Lifecycle.Tail.GapPending=0;Remaining=0;Deferred=TRUE;
                }
                break;
            }
        }
        /* Validate the whole transport-complete batch before publishing HID.
         * Remaining is a hint; no artificial decrement/countdown is required. */
        for(I=0;I<Count;++I){
            Result=N976nY771DecodeEvent(C->Runtime.EventBatch[I],16,&Event);
            if(Result<0){Status=STATUS_DEVICE_DATA_ERROR;break;}
        }
        if(!NT_SUCCESS(Status))break;
        if(C->Runtime.StopRequested)break;
        progressed=TRUE;
        N976nDemoValidatedBatch(&C->Runtime);
        TapCount(TapValidated);
        trace.BatchCount=Count;
        if(C->Runtime.Lifecycle.Service.Completed!=0xFFFFFFFFU)++C->Runtime.Lifecycle.Service.Completed;
        if(C->Runtime.Lifecycle.Service.Packets>0xFFFFFFFFU-Count)C->Runtime.Lifecycle.Service.Packets=0xFFFFFFFFU;
        else C->Runtime.Lifecycle.Service.Packets+=Count;
        for(I=0;I<Count;++I){
            if(C->Runtime.StopRequested)break;
            Result=N976nY771DecodeEvent(C->Runtime.EventBatch[I],16,&Event);
            Remaining=Result==N976nY771Empty?0:Event.Remaining;
            if(Result==N976nY771Coordinate){
                ++C->Runtime.Events;C->Runtime.LastX=Event.X;C->Runtime.LastY=Event.Y;
                C->Runtime.LastAction=Event.Action;
                trace.PacketIndex=I;
                trace.Contact=Event.ContactIndex;
                trace.Action=Event.Action;
                trace.X=Event.X;
                trace.Y=Event.Y;
                ULONGLONG id=TapNewContact(&trace);
                WdfWaitLockAcquire(C->InputLock,NULL);
                Queued=TouchApplyDecodedEventLocked(C,&Event,id)||Queued;
                WdfWaitLockRelease(C->InputLock);
            }
        }
    } while(0);
    if(asserted && !C->Runtime.StopRequested && (NT_SUCCESS(Status)||Deferred)) {
        ULONG dat=0;
        if(!N976nPinRead(&C->Runtime.Pin,0x24,&dat)) {
            Status=STATUS_DEVICE_HARDWARE_ERROR;Deferred=FALSE;
        }
        else if(N976nStuckAssertion(&C->EmptyLowStreak,!(dat&1U),progressed)) {
            ++C->UnproductiveIrqs;
            Status=STATUS_DEVICE_PROTOCOL_ERROR;Deferred=FALSE;
        }
    } else if(!asserted && NT_SUCCESS(Status)) {
        C->EmptyLowStreak=0;++C->SpuriousIrqs;
    }
    /* D0Exit/Release set StopRequested and join this producer before cleanup.
     * Only a clean cancellation yields teardown. Uncertain transfers still stop. */
    if(Status==STATUS_CANCELLED && C->Runtime.StopRequested && !C->Runtime.Quarantined &&
       C->Runtime.Stage==29)return asserted;
    if(!NT_SUCCESS(Status)&&!Deferred){
        ++C->SensorFailures;
        InhibitSensor(C);
        /* Sticky fault is terminal for this claim. No new hardware commands
         * may be sent after the pin provider is inhibited. */
        C->Runtime.Quarantined=1;
        C->Runtime.Stage=90;C->Runtime.Status=(ULONG)Status;
        N976nDemoCallback(&C->Runtime,N976nLifePollFailure);
        InterlockedExchange(&C->Runtime.StopRequested,1);
        TouchQueueAllUpReport(C);
        (void)N976nDemoStop(&C->Runtime);
        N976nDemoRecord(&C->Runtime);
        return asserted;
    }
    if(Queued)TouchDrainInputReports(C);
    WdfWaitLockAcquire(C->InputLock,NULL);
    Active=!C->InputStopping&&!C->RecoveryPending&&TouchAnyContactActiveLocked(C);
    WdfWaitLockRelease(C->InputLock);
    if(Active)TouchArmHoldTimer(C);
    return asserted;
}

/* The framework serializes this PASSIVE ISR under its dedicated interrupt
 * lock. The provider holds pin delivery masked during service. When another
 * bounded batch is waiting, the asserted level requests the next invocation. */
BOOLEAN OnSensorIrq(WDFINTERRUPT Interrupt,ULONG Message)
{
    LONG64 entry=TraceIrqEvent(TraceIsrEnter,0,0,Message,0);
    PDEVICE_CONTEXT C=GetDeviceContext(WdfInterruptGetDevice(Interrupt));
    ULONG reason=0;
    BOOLEAN handled=FALSE;
    /* PrepareHardware bound this exclusive level-triggered GPIO resource to
     * C->Interrupt. The KMDF second argument on this board can be nonzero. */
    if (Interrupt!=C->Interrupt) reason=1;
    else if (!ReadAcquire(&C->SensorArmed)) reason=2;
    else if (ReadAcquire(&C->Runtime.SurpriseLost)) reason=3;
    else {
        InterlockedIncrement(&C->InputInterruptCount);
        handled=N976nServiceTouchEvents(C,(ULONGLONG)entry,Message);
    }
    TraceIrqEvent(TraceIsrExit,entry,handled,reason,Message);
    return handled;
}

EVT_WDF_IO_QUEUE_IO_INTERNAL_DEVICE_CONTROL EvtIoDeviceControl;


NTSTATUS
QueueCreate(
	_In_  WDFDEVICE         Device,
	_Out_ WDFQUEUE* Queue
)
/*++
Routine Description:

	This function creates a default, parallel I/O queue to proces IOCTLs
	from hidclass.sys.

Arguments:

	Device - Handle to a framework device object.

	Queue - Output pointer to a framework I/O queue handle, on success.

Return Value:

	NTSTATUS

--*/
{
	NTSTATUS                status;
	WDF_IO_QUEUE_CONFIG     queueConfig;
	WDF_OBJECT_ATTRIBUTES   queueAttributes;
	WDFQUEUE                queue;
	PQUEUE_CONTEXT          queueContext;

	WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(
		&queueConfig,
		WdfIoQueueDispatchParallel);

	queueConfig.EvtIoInternalDeviceControl = EvtIoDeviceControl;


	WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(
		&queueAttributes,
		QUEUE_CONTEXT);
	queueAttributes.ExecutionLevel = WdfExecutionLevelPassive;

	status = WdfIoQueueCreate(
		Device,
		&queueConfig,
		&queueAttributes,
		&queue);

	if (!NT_SUCCESS(status)) {
		return status;
	}

	queueContext = GetQueueContext(queue);
	queueContext->Queue = queue;
	queueContext->DeviceContext = GetDeviceContext(Device);
	queueContext->OutputReport = 0;

	*Queue = queue;

	return status;
}

VOID
EvtIoDeviceControl(
	_In_  WDFQUEUE          Queue,
	_In_  WDFREQUEST        Request,
	_In_  size_t            OutputBufferLength,
	_In_  size_t            InputBufferLength,
	_In_  ULONG             IoControlCode
)
/*++
Routine Description:

	This event callback function is called when the driver receives an

	(KMDF) IOCTL_HID_Xxx code when handlng IRP_MJ_INTERNAL_DEVICE_CONTROL
	(UMDF) IOCTL_HID_Xxx, IOCTL_UMDF_HID_Xxx when handling IRP_MJ_DEVICE_CONTROL

Arguments:

	Queue - A handle to the queue object that is associated with the I/O request

	Request - A handle to a framework request object.

	OutputBufferLength - The length, in bytes, of the request's output buffer,
			if an output buffer is available.

	InputBufferLength - The length, in bytes, of the request's input buffer, if
			an input buffer is available.

	IoControlCode - The driver or system defined IOCTL associated with the request

Return Value:

	NTSTATUS

--*/
{
	NTSTATUS                status;
	BOOLEAN                 completeRequest = TRUE;
	WDFDEVICE               device = WdfIoQueueGetDevice(Queue);
	PDEVICE_CONTEXT         deviceContext = NULL;
	PQUEUE_CONTEXT          queueContext = GetQueueContext(Queue);
	UNREFERENCED_PARAMETER(OutputBufferLength);
	UNREFERENCED_PARAMETER(InputBufferLength);

	deviceContext = GetDeviceContext(device);

	switch (IoControlCode)
	{
	case IOCTL_HID_GET_DEVICE_DESCRIPTOR:   // METHOD_NEITHER
		//
		// Retrieves the device's HID descriptor.
		//
		_Analysis_assume_(deviceContext->HidDescriptor.bLength != 0);
		status = RequestCopyFromBuffer(Request,
			&deviceContext->HidDescriptor,
			deviceContext->HidDescriptor.bLength);
		break;

	case IOCTL_HID_GET_DEVICE_ATTRIBUTES:   // METHOD_NEITHER
		//
		//Retrieves a device's attributes in a HID_DEVICE_ATTRIBUTES structure.
		//
		status = RequestCopyFromBuffer(Request,
			&queueContext->DeviceContext->HidDeviceAttributes,
			sizeof(HID_DEVICE_ATTRIBUTES));
		break;

	case IOCTL_HID_GET_REPORT_DESCRIPTOR:   // METHOD_NEITHER
		//
		//Obtains the report descriptor for the HID device.
		//
		status = RequestCopyFromBuffer(Request,
			deviceContext->ReportDescriptor,
			deviceContext->HidDescriptor.DescriptorList[0].wReportLength);
		break;

	case IOCTL_HID_READ_REPORT:             // METHOD_NEITHER
		//
		// Returns a report from the device into a class driver-supplied
		// buffer.
		//
		status = ReadReport(queueContext, Request, &completeRequest);
		break;

	case IOCTL_HID_WRITE_REPORT:            // METHOD_NEITHER
		//
		// Transmits a class driver-supplied report to the device.
		//
		status = WriteReport(queueContext, Request);
		break;

	case IOCTL_HID_GET_FEATURE:             // METHOD_OUT_DIRECT

		status = GetFeature(queueContext, Request);
		break;

	case IOCTL_HID_SET_FEATURE:             // METHOD_IN_DIRECT

		status = SetFeature(queueContext, Request);
		break;

	case IOCTL_HID_GET_INPUT_REPORT:        // METHOD_OUT_DIRECT

		status = GetInputReport(queueContext, Request);
		break;

	case IOCTL_HID_SET_OUTPUT_REPORT:       // METHOD_IN_DIRECT

		status = SetOutputReport(queueContext, Request);
		break;


	case IOCTL_HID_GET_STRING:                      // METHOD_NEITHER

		status = GetString(Request);
		break;

	case IOCTL_HID_GET_INDEXED_STRING:              // METHOD_OUT_DIRECT

		status = GetIndexedString(Request);
		break;

	case IOCTL_HID_SEND_IDLE_NOTIFICATION_REQUEST:  // METHOD_NEITHER
		//
		// This has the USBSS Idle notification callback. If the lower driver
		// can handle it (e.g. USB stack can handle it) then pass it down
		// otherwise complete it here as not inplemented. For a virtual
		// device, idling is not needed.
		//
		// Not implemented. fall through...
		//
	case IOCTL_HID_ACTIVATE_DEVICE:                 // METHOD_NEITHER
	case IOCTL_HID_DEACTIVATE_DEVICE:               // METHOD_NEITHER
	case IOCTL_GET_PHYSICAL_DESCRIPTOR:             // METHOD_OUT_DIRECT
		//
		// We don't do anything for these IOCTLs but some minidrivers might.
		//
		// Not implemented. fall through...
		//
	default:
		status = STATUS_NOT_IMPLEMENTED;
		break;
	}

	//
	// Complete the request. Information value has already been set by request
	// handlers.
	//
	if (completeRequest) {
		WdfRequestComplete(Request, status);
	}
}

NTSTATUS
RequestCopyFromBuffer(
	_In_  WDFREQUEST        Request,
	_In_  PVOID             SourceBuffer,
	_When_(NumBytesToCopyFrom == 0, __drv_reportError(NumBytesToCopyFrom cannot be zero))
	_In_  size_t            NumBytesToCopyFrom
)
/*++

Routine Description:

	A helper function to copy specified bytes to the request's output memory

Arguments:

	Request - A handle to a framework request object.

	SourceBuffer - The buffer to copy data from.

	NumBytesToCopyFrom - The length, in bytes, of data to be copied.

Return Value:

	NTSTATUS

--*/
{
	NTSTATUS                status;
	WDFMEMORY               memory;
	size_t                  outputBufferLength;

	status = WdfRequestRetrieveOutputMemory(Request, &memory);
	if (!NT_SUCCESS(status)) {
		return status;
	}

	WdfMemoryGetBuffer(memory, &outputBufferLength);
	if (outputBufferLength < NumBytesToCopyFrom) {
		status = STATUS_INVALID_BUFFER_SIZE;
		return status;
	}

	status = WdfMemoryCopyFromBuffer(memory,
		0,
		SourceBuffer,
		NumBytesToCopyFrom);
	if (!NT_SUCCESS(status)) {

		return status;
	}
	WdfRequestSetInformation(Request, NumBytesToCopyFrom);
	return status;
}

NTSTATUS
ReadReport(
	_In_  PQUEUE_CONTEXT    QueueContext,
	_In_  WDFREQUEST        Request,
	_Always_(_Out_)
	BOOLEAN* CompleteRequest
)
/*++

Routine Description:

	Handles IOCTL_HID_READ_REPORT for the HID collection. Normally the request
	will be forwarded to a manual queue for further process. In that case, the
	caller should not try to complete the request at this time, as the request
	will later be retrieved back from the manually queue and completed there.
	However, if for some reason the forwarding fails, the caller still need
	to complete the request with proper error code immediately.

Arguments:

	QueueContext - The object context associated with the queue

	Request - Pointer to  Request Packet.

	CompleteRequest - A boolean output value, indicating whether the caller
			should complete the request or not

Return Value:

	NT status code.

--*/
{
	NTSTATUS                status;

	//
	// forward the request to manual queue
	//
	status = WdfRequestForwardToIoQueue(
		Request,
		QueueContext->DeviceContext->ManualQueue);
	if (!NT_SUCCESS(status)) {
		*CompleteRequest = TRUE;
	}
	else {
		*CompleteRequest = FALSE;
		TouchDrainInputReports(QueueContext->DeviceContext);
	}

	return status;
}

NTSTATUS
WriteReport(
	_In_  PQUEUE_CONTEXT    QueueContext,
	_In_  WDFREQUEST        Request
)
/*++

Routine Description:

	Handles IOCTL_HID_WRITE_REPORT all the collection.

Arguments:

	QueueContext - The object context associated with the queue

	Request - Pointer to  Request Packet.

Return Value:

	NT status code.

--*/

{
	NTSTATUS                status;
	HID_XFER_PACKET         packet;
	ULONG                   reportSize;
	PHIDMINI_OUTPUT_REPORT  outputReport;

	status = RequestGetHidXferPacket_ToWriteToDevice(
		Request,
		&packet);
	if (!NT_SUCCESS(status)) {
		return status;
	}

	if (packet.reportId != CONTROL_COLLECTION_REPORT_ID) {
		//
		// Return error for unknown collection
		//
		status = STATUS_INVALID_PARAMETER;
		return status;
	}

	//
	// before touching buffer make sure buffer is big enough.
	//
	reportSize = sizeof(HIDMINI_OUTPUT_REPORT);

	if (packet.reportBufferLen < reportSize) {
		status = STATUS_INVALID_BUFFER_SIZE;

		return status;
	}

	outputReport = (PHIDMINI_OUTPUT_REPORT)packet.reportBuffer;

	//
	// Store the device data in device extension.
	//
	QueueContext->DeviceContext->DeviceData = outputReport->Data;

	//
	// set status and information
	//
	WdfRequestSetInformation(Request, reportSize);
	return status;
}


HRESULT
GetFeature(
	_In_  PQUEUE_CONTEXT    QueueContext,
	_In_  WDFREQUEST        Request
)
/*++

Routine Description:

	Handles IOCTL_HID_GET_FEATURE for all the collection.

Arguments:

	QueueContext - The object context associated with the queue

	Request - Pointer to  Request Packet.

Return Value:

	NT status code.

--*/
{
	NTSTATUS                status;
	HID_XFER_PACKET         packet;
	ULONG                   reportSize;

	UNREFERENCED_PARAMETER(QueueContext);
	status = RequestGetHidXferPacket_ToReadFromDevice(
		Request,
		&packet);
	if (!NT_SUCCESS(status)) {
		return status;
	}

	if (packet.reportId != CONTROL_COLLECTION_REPORT_ID) {
		//
		// If collection ID is not for control collection then handle
		// this request just as you would for a regular collection.
		//
		status = STATUS_INVALID_PARAMETER;


		return status;
	}

	//
	// Since output buffer is for write only (no read allowed by UMDF in output
	// buffer), any read from output buffer would be reading garbage), so don't
	// let app embed custom control code in output buffer. The minidriver can
	// support multiple features using separate report ID instead of using
	// custom control code. Since this is targeted at report ID 1, we know it
	// is a request for getting attributes.
	//
	// While KMDF does not enforce the rule (disallow read from output buffer),
	// it is good practice to not do so.
	//

	reportSize = sizeof(features);
	if (packet.reportBufferLen < reportSize) {
		status = STATUS_INVALID_BUFFER_SIZE;


		return status;
	}

	//
	// Since this device has one report ID, hidclass would pass on the report
	// ID in the buffer (it wouldn't if report descriptor did not have any report
	// ID). However, since UMDF allows only writes to an output buffer, we can't
	// "read" the report ID from "output" buffer. There is no need to read the
	// report ID since we get it other way as shown above, however this is
	// something to keep in mind.
	//
	packet.reportBuffer[0] = features.reportId;
	packet.reportBuffer[1] = features.DIG_TouchScreenContactCountMaximum;

	//
	// Report how many bytes were copied
	//
	WdfRequestSetInformation(Request, reportSize);
	return status;
}

NTSTATUS
SetFeature(
	_In_  PQUEUE_CONTEXT    QueueContext,
	_In_  WDFREQUEST        Request
)
/*++

Routine Description:

	Handles IOCTL_HID_SET_FEATURE for all the collection.
	For control collection (custom defined collection) it handles
	the user-defined control codes for sideband communication

Arguments:

	QueueContext - The object context associated with the queue

	Request - Pointer to Request Packet.

Return Value:

	NT status code.

--*/
{
	NTSTATUS                status;
	HID_XFER_PACKET         packet;
	ULONG                   reportSize;
	PHIDMINI_CONTROL_INFO   controlInfo;
	PHID_DEVICE_ATTRIBUTES  hidAttributes = &QueueContext->DeviceContext->HidDeviceAttributes;

	status = RequestGetHidXferPacket_ToWriteToDevice(
		Request,
		&packet);
	if (!NT_SUCCESS(status)) {
		return status;
	}

	if (packet.reportId != CONTROL_COLLECTION_REPORT_ID) {
		//
		// If collection ID is not for control collection then handle
		// this request just as you would for a regular collection.
		//
		status = STATUS_INVALID_PARAMETER;


		return status;
	}

	//
	// before touching control code make sure buffer is big enough.
	//
	reportSize = sizeof(HIDMINI_CONTROL_INFO);

	if (packet.reportBufferLen < reportSize) {
		status = STATUS_INVALID_BUFFER_SIZE;


		return status;
	}

	controlInfo = (PHIDMINI_CONTROL_INFO)packet.reportBuffer;

	switch (controlInfo->ControlCode)
	{
	case HIDMINI_CONTROL_CODE_SET_ATTRIBUTES:
		//
		// Store the device attributes in device extension
		//
		hidAttributes->ProductID = controlInfo->u.Attributes.ProductID;
		hidAttributes->VendorID = controlInfo->u.Attributes.VendorID;
		hidAttributes->VersionNumber = controlInfo->u.Attributes.VersionNumber;

		//
		// set status and information
		//
		WdfRequestSetInformation(Request, reportSize);
		break;

	case HIDMINI_CONTROL_CODE_DUMMY1:
		status = STATUS_NOT_IMPLEMENTED;

		break;

	case HIDMINI_CONTROL_CODE_DUMMY2:
		status = STATUS_NOT_IMPLEMENTED;

		break;

	default:
		status = STATUS_NOT_IMPLEMENTED;
		break;
	}
	return status;
}

NTSTATUS
GetInputReport(
	_In_  PQUEUE_CONTEXT    QueueContext,
	_In_  WDFREQUEST        Request
)
/*++

Routine Description:

	Handles IOCTL_HID_GET_INPUT_REPORT for all the collection.

Arguments:

	QueueContext - The object context associated with the queue

	Request - Pointer to Request Packet.

Return Value:

	NT status code.

--*/
{
	NTSTATUS                status;
	HID_XFER_PACKET         packet;
	ULONG                   reportSize;
	PHIDMINI_INPUT_REPORT   reportBuffer;

	status = RequestGetHidXferPacket_ToReadFromDevice(
		Request,
		&packet);
	if (!NT_SUCCESS(status)) {
		return status;
	}

	if (packet.reportId != CONTROL_COLLECTION_REPORT_ID) {
		//
		// If collection ID is not for control collection then handle
		// this request just as you would for a regular collection.
		//
		status = STATUS_INVALID_PARAMETER;

		return status;
	}

	reportSize = sizeof(HIDMINI_INPUT_REPORT);
	if (packet.reportBufferLen < reportSize) {
		status = STATUS_INVALID_BUFFER_SIZE;

		return status;
	}

	reportBuffer = (PHIDMINI_INPUT_REPORT)(packet.reportBuffer);

	reportBuffer->ReportId = CONTROL_COLLECTION_REPORT_ID;
	reportBuffer->Data = QueueContext->OutputReport;

	//
	// Report how many bytes were copied
	//
	WdfRequestSetInformation(Request, reportSize);
	return status;
}


NTSTATUS
SetOutputReport(
	_In_  PQUEUE_CONTEXT    QueueContext,
	_In_  WDFREQUEST        Request
)
/*++

Routine Description:

	Handles IOCTL_HID_SET_OUTPUT_REPORT for all the collection.

Arguments:

	QueueContext - The object context associated with the queue

	Request - Pointer to Request Packet.

Return Value:

	NT status code.

--*/
{
	NTSTATUS                status;
	HID_XFER_PACKET         packet;
	ULONG                   reportSize;
	PHIDMINI_OUTPUT_REPORT  reportBuffer;

	status = RequestGetHidXferPacket_ToWriteToDevice(
		Request,
		&packet);
	if (!NT_SUCCESS(status)) {
		return status;
	}

	if (packet.reportId != CONTROL_COLLECTION_REPORT_ID) {
		//
		// If collection ID is not for control collection then handle
		// this request just as you would for a regular collection.
		//
		status = STATUS_INVALID_PARAMETER;

		return status;
	}

	//
	// before touching buffer make sure buffer is big enough.
	//
	reportSize = sizeof(HIDMINI_OUTPUT_REPORT);

	if (packet.reportBufferLen < reportSize) {
		status = STATUS_INVALID_BUFFER_SIZE;
		return status;
	}

	reportBuffer = (PHIDMINI_OUTPUT_REPORT)packet.reportBuffer;

	QueueContext->OutputReport = reportBuffer->Data;

	//
	// Report how many bytes were copied
	//
	WdfRequestSetInformation(Request, reportSize);
	return status;
}


NTSTATUS
GetStringId(
	_In_  WDFREQUEST        Request,
	_Out_ ULONG* StringId,
	_Out_ ULONG* LanguageId
)
/*++

Routine Description:

	Helper routine to decode IOCTL_HID_GET_INDEXED_STRING and IOCTL_HID_GET_STRING.

Arguments:

	Request - Pointer to Request Packet.

Return Value:

	NT status code.

--*/
{
	NTSTATUS                status;
	ULONG                   inputValue;

	WDF_REQUEST_PARAMETERS  requestParameters;

	//
	// IOCTL_HID_GET_STRING:                      // METHOD_NEITHER
	// IOCTL_HID_GET_INDEXED_STRING:              // METHOD_OUT_DIRECT
	//
	// The string id (or string index) is passed in Parameters.DeviceIoControl.
	// Type3InputBuffer. However, Parameters.DeviceIoControl.InputBufferLength
	// was not initialized by hidclass.sys, therefore trying to access the
	// buffer with WdfRequestRetrieveInputMemory will fail
	//
	// Another problem with IOCTL_HID_GET_INDEXED_STRING is that METHOD_OUT_DIRECT
	// expects the input buffer to be Irp->AssociatedIrp.SystemBuffer instead of
	// Type3InputBuffer. That will also fail WdfRequestRetrieveInputMemory.
	//
	// The solution to the above two problems is to get Type3InputBuffer directly
	//
	// Also note that instead of the buffer's content, it is the buffer address
	// that was used to store the string id (or index)
	//

	WDF_REQUEST_PARAMETERS_INIT(&requestParameters);
	WdfRequestGetParameters(Request, &requestParameters);

	inputValue = PtrToUlong(
		requestParameters.Parameters.DeviceIoControl.Type3InputBuffer);

	status = STATUS_SUCCESS;

	//
	// The least significant two bytes of the INT value contain the string id.
	//
	*StringId = (inputValue & 0x0ffff);

	//
	// The most significant two bytes of the INT value contain the language
	// ID (for example, a value of 1033 indicates English).
	//
	*LanguageId = (inputValue >> 16);
	return status;
}


NTSTATUS
GetIndexedString(
	_In_  WDFREQUEST        Request
)
/*++

Routine Description:

	Handles IOCTL_HID_GET_INDEXED_STRING

Arguments:

	Request - Pointer to Request Packet.

Return Value:

	NT status code.

--*/
{
	NTSTATUS                status;
	ULONG                   languageId, stringIndex;

	status = GetStringId(Request, &stringIndex, &languageId);

	// While we don't use the language id, some minidrivers might.
	//
	UNREFERENCED_PARAMETER(languageId);

	if (NT_SUCCESS(status)) {

		if (stringIndex != VHIDMINI_DEVICE_STRING_INDEX)
		{
			status = STATUS_INVALID_PARAMETER;

			return status;
		}

		status = RequestCopyFromBuffer(Request, VHIDMINI_DEVICE_STRING, sizeof(VHIDMINI_DEVICE_STRING));
	}
	return status;
}


NTSTATUS
GetString(
	_In_  WDFREQUEST        Request
)
/*++

Routine Description:

	Handles IOCTL_HID_GET_STRING.

Arguments:

	Request - Pointer to Request Packet.

Return Value:

	NT status code.

--*/
{
	NTSTATUS                status;
	ULONG                   languageId, stringId;
	size_t                  stringSizeCb;
	PWSTR                   string;

	status = GetStringId(Request, &stringId, &languageId);

	// While we don't use the language id, some minidrivers might.
	//
	UNREFERENCED_PARAMETER(languageId);

	if (!NT_SUCCESS(status)) {
		return status;
	}

	switch (stringId) {
	case HID_STRING_ID_IMANUFACTURER:
		stringSizeCb = sizeof(VHIDMINI_MANUFACTURER_STRING);
		string = VHIDMINI_MANUFACTURER_STRING;
		break;
	case HID_STRING_ID_IPRODUCT:
		stringSizeCb = sizeof(VHIDMINI_PRODUCT_STRING);
		string = VHIDMINI_PRODUCT_STRING;
		break;
	case HID_STRING_ID_ISERIALNUMBER:
		stringSizeCb = sizeof(VHIDMINI_SERIAL_NUMBER_STRING);
		string = VHIDMINI_SERIAL_NUMBER_STRING;
		break;
	default:
		status = STATUS_INVALID_PARAMETER;

		return status;
	}

	status = RequestCopyFromBuffer(Request, string, stringSizeCb);
	return status;
}


NTSTATUS
ManualQueueCreate(
	_In_  WDFDEVICE         Device,
	_Out_ WDFQUEUE* Queue
)
/*++
Routine Description:

	This function creates a manual I/O queue to receive IOCTL_HID_READ_REPORT
	forwarded from the device's default queue handler.

	Read requests wait for scanner input or an active touch gesture report.

Arguments:

	Device - Handle to a framework device object.

	Queue - Output pointer to a framework I/O queue handle, on success.

Return Value:

	NTSTATUS

--*/
{
	NTSTATUS                status;
	WDF_IO_QUEUE_CONFIG     queueConfig;
	WDF_OBJECT_ATTRIBUTES   queueAttributes;
	WDFQUEUE                queue;
	PMANUAL_QUEUE_CONTEXT   queueContext;

	WDF_IO_QUEUE_CONFIG_INIT(
		&queueConfig,
		WdfIoQueueDispatchManual);

	WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(
		&queueAttributes,
		MANUAL_QUEUE_CONTEXT);

	status = WdfIoQueueCreate(
		Device,
		&queueConfig,
		&queueAttributes,
		&queue);

	if (!NT_SUCCESS(status)) {


		return status;
	}

	queueContext = GetManualQueueContext(queue);
	queueContext->Queue = queue;
	queueContext->DeviceContext = GetDeviceContext(Device);

	*Queue = queue;
	return status;
}
