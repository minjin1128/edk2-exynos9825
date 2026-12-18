// CPU-only station admission. Called by the sole PASSIVE worker after retirement.
#pragma once
// FIX17. Return the FIRST decision of the original short-circuit path.
// Never translate a nonzero reason to BOOLEAN success.
enum GATE_REASON {
    GateAccepted, GateNoAssociation, GateCut, GateFrameLimit, GateAllocate,
    GateHidden, GateLateNoAssociation, GateLateCut, GateNoHook,
    GateClosing, GateNoPeer, GateGated, GateRxOff, GateRun, GateIf, GateFlags,
    GateLength, GateLost, GateLinkState, GateCxRun, GateCxAssociation, GateCxNotJoined,
    GateInvalid, GateNotEapol, GateSource, GatePrivacyDenied, GateGroupDestination,
    GateBody, GateDirectedOff, GateDestination, GateBroadcastOff, GateMulticastOff,
    GateBridgeDestination, GateBridgeSource, GateRestrict, GateDataDenied,
    GateQueueArgs, GateAdapter, GateNoQueue, GateDisconnected, GateQueueRun,
    GateQueueAssociation, GateQueueIf, GateFull, GateFrameForOs, GateReasonCount
};
enum GATE_COMMAND {
    GateReceived, GateQueueFailed, GateDispatchFailed, GateParseFailed, GateUnsupported,
    GateApplied, GateCleared, GatePrivacy, GateCommandCount
};
#ifdef __cplusplus
extern "C" {
#endif
void GateCommand(unsigned eventId,unsigned mask);
void GateBegin(unsigned long long run,unsigned long long assoc,unsigned attempt);
unsigned GateSample(void *device);
void GateRecord(unsigned long long run,unsigned attempt,unsigned kind,unsigned reason,unsigned sample);
#ifdef __cplusplus
}
#endif
#ifdef _KERNEL_MODE
#include <ntdef.h>
typedef UINT8 CX_U8;
typedef UINT16 CX_U16;
typedef UINT32 CX_U32;
#else
#include <stdint.h>
typedef uint8_t CX_U8;
typedef uint16_t CX_U16;
typedef uint32_t CX_U32;
#endif
#ifdef __cplusplus
extern "C" {
#endif
enum { CxFilterDirected=1,CxFilterMulticast=2,CxFilterAllMulticast=4,CxFilterBroadcast=8,
       CxFilterMask=15,CxMaxMulticast=32 };
struct CX_RX_FILTER {
    CX_U32 PacketMask, Count;
    CX_U8 Multicast[CxMaxMulticast][6];
    CX_U8 EapolAlways, EapolWithoutKey;
};
unsigned CxFilterResult(const struct CX_RX_FILTER *,const CX_U8 station[6],const CX_U8 peer[6],
                   int secure,int authorized,int pairwise,const CX_U8 *eth,CX_U16 bytes);
#ifdef __cplusplus
}
#endif
