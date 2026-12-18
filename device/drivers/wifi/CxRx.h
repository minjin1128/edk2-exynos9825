#pragma once
#include <ntddk.h>
#include <wdf.h>
#include <netadaptercx.h>
#include "NetRxSink.h"

// Applied by the one FDO after NetAdapterCreate and before NetAdapterStart.
// The system-managed fragment size must cover a native 802.11 header and MSDU.
enum { N976nRxFrameBytes = 2066, N976nRxQueueLimit = 16, N976nRxSystemBufferBytes = N976nRxFrameBytes + 1 };
enum N976N_RX_LINK { N976nRxDisconnected, N976nRxOpen, N976nRxEapol, N976nRxProtected };

NTSTATUS N976nRxConfigure(NETADAPTER Adapter);
EVT_NET_ADAPTER_CREATE_RXQUEUE N976nRxCreateQueue;

// The single association owner orders peer acceptance/loss against credit
// posts, and stamps each receive owner/session with a unique AssociationId.
// Rebinding requires a new id and drain/fence of all old outstanding credits.
// Run identifies the real live D0, never a fabricated host counter.
// Call Clear before disconnect, key transitions, D0 exit or adapter removal.
BOOLEAN N976nRxSetPeer(NETADAPTER Adapter, ULONGLONG Run, ULONGLONG AssociationId,
                      UCHAR IfId, const UCHAR Station[6], const UCHAR Bssid[6], N976N_RX_LINK Mode);
VOID N976nRxClearPeer(NETADAPTER Adapter, ULONGLONG Run, ULONGLONG AssociationId);

// The owner keeps the NETADAPTER alive until the producer has drained. The
// CPU buffer is borrowed only for this call, after checked DMA retirement.
extern "C" void N976nRxDeliverRetired(void *Adapter, ULONGLONG Run, ULONGLONG AssociationId,
                                     UCHAR IfId, USHORT Flags, const UCHAR *CpuBytes, USHORT Length);

// Called by the single worker after accepting the station association. The sink
// is valid while that worker owns a reference to this adapter and credit pool.
BOOLEAN N976nRxBindSink(NETADAPTER Adapter, ULONGLONG Run, ULONGLONG AssociationId,
                       N976N_NET_RX_SINK *Sink);

// The single owner must have positive WinSecCanData(pairwise) evidence and
// a completed WinTransportCutRx for this transition. Its OnData also checks
// WinSecCanData for the actual frame destination before calling the RX sink.
BOOLEAN N976nRxAuthorizePeer(NETADAPTER Adapter, ULONGLONG Run, ULONGLONG Association,
                             BOOLEAN AllowGroup);
BOOLEAN N976nRxRestrictPeer(NETADAPTER Adapter, ULONGLONG Run, ULONGLONG Association);
unsigned N976nRxDeliveryResult(void *Adapter, ULONGLONG Run, ULONGLONG Association,
              UCHAR IfId, USHORT Flags,const UCHAR *Bytes,USHORT Length);
