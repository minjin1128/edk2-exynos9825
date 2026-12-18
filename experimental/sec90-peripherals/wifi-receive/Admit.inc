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
