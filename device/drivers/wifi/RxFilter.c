#include "RxFilter.h"
#ifdef _KERNEL_MODE
#include <ntddk.h>
#else
#include <string.h>
#endif

unsigned CxFilterResult(const struct CX_RX_FILTER *p,const CX_U8 station[6],const CX_U8 peer[6],
                   int secure,int authorized,int pairwise,const CX_U8 *eth,CX_U16 bytes)
{
    static const CX_U8 pae[6]={1,0x80,0xc2,0,0,3}, all[6]={255,255,255,255,255,255};
    unsigned i;
    if(!p || !eth || !station || !peer || bytes<14 || p->Count>CxMaxMulticast) return GateInvalid;
    const unsigned group=(unsigned)(eth[0]&1);
    if(secure && !authorized) {
        const unsigned exemption=p->EapolAlways|(pairwise?0u:p->EapolWithoutKey);
        if(bytes<18 || eth[12]!=0x88 || eth[13]!=0x8e) return GateNotEapol;
        if(memcmp(eth+6,peer,6)) return GateSource;
        if(!(exemption & (group?2u:1u))) return GatePrivacyDenied;
        if(group && memcmp(eth,pae,6)) return GateGroupDestination;
        if(((unsigned)eth[16]*256u+eth[17])>(unsigned)bytes-18) return GateBody;
    }
    if(!group) {
        if(!(p->PacketMask&CxFilterDirected)) return GateDirectedOff;
        return !memcmp(eth,station,6)?GateAccepted:GateDestination;
    }
    if(!memcmp(eth,all,6)) return (p->PacketMask&CxFilterBroadcast)?GateAccepted:GateBroadcastOff;
    if(p->PacketMask&CxFilterAllMulticast) return GateAccepted;
    if(p->PacketMask&CxFilterMulticast)
        for(i=0;i<p->Count;++i) if(!memcmp(p->Multicast[i],eth,6)) return GateAccepted;
    return GateMulticastOff;
}
