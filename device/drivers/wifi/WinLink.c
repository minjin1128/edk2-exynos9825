// SPDX-License-Identifier: MIT
#include "WinLink.h"
#include "WinRxTrace.h"
#include <string.h>

enum { GetBssid=23, SetSsid=26, SetInfra=20, Disassoc=52, GetVar=262, SetVar=263,
       JoinTimeoutMs=10000, LeaveTimeoutMs=3000, HandshakeTimeoutMs=30000, NotAssociated=-17 };
static RADIO_U16 Le16(const RADIO_U8 *p) { return (RADIO_U16)(p[0]|(p[1]<<8)); }
static RADIO_U32 Le32(const RADIO_U8 *p) { return Le16(p)|((RADIO_U32)Le16(p+2)<<16); }
static RADIO_U16 Be16(const RADIO_U8 *p) { return (RADIO_U16)((p[0]<<8)|p[1]); }
static RADIO_U32 Be32(const RADIO_U8 *p) { return ((RADIO_U32)Be16(p)<<16)|Be16(p+2); }
static void Put16(RADIO_U8 *p,unsigned n) { p[0]=(RADIO_U8)n;p[1]=(RADIO_U8)(n>>8); }
static void Put32(RADIO_U8 *p,unsigned n) { Put16(p,n);Put16(p+2,n>>16); }
static int ZeroMac(const RADIO_U8 *a) { return !(a[0]|a[1]|a[2]|a[3]|a[4]|a[5]); }
static int Suite(const RADIO_U8 *p,unsigned type) { return !memcmp(p,"\x00\x0f\xac",3) && p[3]==type; }

// Validate the complete pairwise/AKM lists before accepting either suite. The
// optional PMKID and group-management cipher are bounded, never retained.
static int Rsn(const RADIO_U8 *p,unsigned n,int selected) {
    if(n<8 || Le16(p)!=1 || !Suite(p+2,4)) return 0;
    p+=6; n-=6;
    for(unsigned list=0;list<2;list++) {
        if(n<2) return 0;
        unsigned count=Le16(p), found=0;
        p+=2; n-=2;
        if(!count || count>n/4 || (selected && count!=1)) return 0;
        for(unsigned i=0;i<count;i++) if(Suite(p+i*4,list?2:4)) found=1;
        if(!found) return 0;
        n-=count*4; p+=count*4;
    }
    if(!n) return 1;
    if(n<2 || (Le16(p)&0x0040u) || (selected && (Le16(p)&0x0080u))) return 0;
    p+=2; n-=2;
    if(!n) return 1;
    if(n<2) return 0;
    unsigned ids=Le16(p);
    n-=2;
    if(ids>n/16) return 0;
    n-=16*ids;
    return n==0 || n==4;
}

static int CheckIes(const RADIO_U8 *p,unsigned n,enum WIN_LINK_PROFILE profile,int selected) {
    unsigned rsn=0;
    if(n && !p) return 0;
    while(n) {
        if(n<2 || p[1]>n-2) return 0;
        unsigned id=p[0],bytes=p[1];
        if(id==48) {
            if(profile!=WinLinkPskCcmp || rsn || !Rsn(p+2,bytes,selected)) return 0;
            rsn=1;
        }
        if(profile==WinLinkOpen && id==221 && bytes>=4 && !memcmp(p+2,"\x00\x50\xf2\x01",4)) return 0;
        p+=2+bytes; n-=2+bytes;
    }
    return profile==WinLinkPskCcmp ? rsn==1 : profile==WinLinkOpen;
}
enum WIN_LINK_PROFILE WinLinkAdvertisedProfile(RADIO_U16 capability,const RADIO_U8 *ies,RADIO_U16 bytes) {
    if(!(capability&1u) || (capability&2u) || !ies || !bytes) return WinLinkUnsupportedProfile;
    enum WIN_LINK_PROFILE profile=(capability&0x10)?WinLinkPskCcmp:WinLinkOpen;
    return CheckIes(ies,bytes,profile,0)?profile:WinLinkUnsupportedProfile;
}
int WinLinkTargetAllowed(const struct WIN_LINK_TARGET *t) {
    if(!t || !t->SsidLength || t->SsidLength>sizeof(t->Ssid) || ZeroMac(t->Bssid) ||
       (t->Bssid[0]&1u) || !t->Chanspec || !(t->Capability&1u) || (t->Capability&2u) ||
       t->IfId || t->BssCfg || t->RequirePmf) return 0;
    if(t->Profile!=WinLinkOpen && t->Profile!=WinLinkPskCcmp) return 0;
    return WinLinkAdvertisedProfile(t->Capability,t->BeaconIes,t->BeaconBytes)==t->Profile;
}
#include "JoinEvents.inc"

static int Command(struct WIN_LINK *l,RADIO_U32 command,const RADIO_U8 *in,RADIO_U16 bytes,
                   RADIO_U8 *out,RADIO_U16 capacity,RADIO_U16 *copied,RADIO_I32 *status) {
    *copied=0; *status=0;
    if(l->TransportLost) return 0;
    if(l->Io.Exchange(l->Io.Context,l->Run,command,in,bytes,out,capacity,copied,status)!=1 ||
       *copied>capacity) { l->TransportLost=1; return 0; }
    return 1;
}
static int Iovar(struct WIN_LINK *l,int set,const char *name,const RADIO_U8 *arg,unsigned bytes,
                 RADIO_U8 *out,RADIO_U16 capacity,RADIO_U16 *actual) {
    RADIO_U8 buffer[64];
    size_t len=strlen(name)+1;
    RADIO_I32 status;
    if(len>sizeof(buffer) || bytes>sizeof(buffer)-len) return 0;
    memcpy(buffer,name,len); if(bytes) memcpy(buffer+len,arg,bytes);
    return Command(l,set?SetVar:GetVar,buffer,(RADIO_U16)(len+bytes),out,capacity,actual,&status) && !status;
}
static int SetInt(struct WIN_LINK *l,const char *name,unsigned value) {
    RADIO_U8 word[4]; RADIO_U16 actual;
    Put32(word,value);
    return Iovar(l,1,name,word,4,0,0,&actual);
}
static int Configure(struct WIN_LINK *l) {
    static const RADIO_U8 bits[]={0,3,5,6,7,11,12,16};
    static const RADIO_U8 one[]={1,0,0,0};
    // The station selects exactly one cipher and AKM. Keep advertised SAE/PMF
    // capabilities of the AP out of the local association request.
    static const RADIO_U8 ownRsn[]={48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0};
    RADIO_U8 mask[16]; RADIO_U16 actual; RADIO_I32 status;
    int protectedBss=l->Profile==WinLinkPskCcmp;
    if(!Iovar(l,0,"event_msgs",0,0,mask,sizeof(mask),&actual) || actual!=sizeof(mask)) return 0;
    for(unsigned i=0;i<sizeof(bits);i++) mask[bits[i]/8]|=(RADIO_U8)(1u<<(bits[i]%8));
    return Iovar(l,1,"event_msgs",mask,sizeof(mask),0,0,&actual) &&
           Command(l,SetInfra,one,sizeof(one),0,0,&actual,&status) && !status &&
           SetInt(l,"wpa_auth",protectedBss?0x80:0) && SetInt(l,"auth",0) &&
           SetInt(l,"wsec",protectedBss?4:0) && SetInt(l,"mfp",0) &&
           Iovar(l,1,"wpaie",ownRsn,protectedBss?sizeof(ownRsn):0,0,0,&actual);
}
static void End(struct WIN_LINK *l,enum WIN_LINK_RESULT result,int fenced) {
    WinRxTrace(l->Io.Context,l->Run,l->Association,RxTraceEnd,0,(RADIO_U32)result,0,0,0,0,0);
    int connected=l->LinkAnnounced;
    l->State=fenced?WinLinkBlocked:WinLinkIdle;
    l->Reason=result; l->Armed=0; l->LinkAnnounced=0;
    memset(&l->Bodies,0,sizeof(l->Bodies));
    l->Io.Notice(l->Io.Context,l->Run,l->Association,connected?WinDisconnected:WinAssociationFailed,
                 result,l->Peer,0);
}
static void Leave(struct WIN_LINK *l,enum WIN_LINK_RESULT why,RADIO_U64 now) {
    if(l->State==WinLinkLeaving || l->State==WinLinkIdle || l->State==WinLinkBlocked) return;
    l->State=WinLinkLeaving; l->Reason=why; l->StartMs=now; l->DeadlineMs=LeaveTimeoutMs;
    if(l->Io.Path(l->Io.Context,l->Run,l->Association,l->Peer,WinPathGate)<0 || l->TransportLost) {
        (void)l->Io.Path(l->Io.Context,l->Run,l->Association,l->Peer,WinPathClose);
        End(l,why,1); return;
    }
    if(l->Armed && !l->Lost) {
        RADIO_U8 scb[12]={0}; RADIO_U16 count; RADIO_I32 status;
        Put32(scb,8); memcpy(scb+4,l->Peer,6);
        l->SentLeave=1;
        if(!Command(l,Disassoc,scb,sizeof(scb),0,0,&count,&status) || (status && status!=NotAssociated)) {
            (void)l->Io.Path(l->Io.Context,l->Run,l->Association,l->Peer,WinPathClose);
            End(l,why,1); return;
        }
        if(status==NotAssociated) l->Lost=1;
    }
    if(!l->Armed || l->Lost) {
        int path=l->Io.Path(l->Io.Context,l->Run,l->Association,l->Peer,WinPathClose);
        if(path) End(l,why,path<0);
    }
}
enum WIN_LINK_RESULT WinLinkConnect(struct WIN_LINK *l,const struct WIN_LINK_IO *io,
        RADIO_U64 run,RADIO_U64 assoc,const struct WIN_LINK_TARGET *t,RADIO_U64 now) {
    if(!l || !io || !io->Exchange || !io->Notice || !io->Path || !run || !assoc) return WinLinkInvalid;
    if(l->State!=WinLinkIdle || (l->Run==run && assoc<=l->Association)) return WinLinkBusy;
    if(!WinLinkTargetAllowed(t)) return WinLinkUnsupported;
    memset(l,0,sizeof(*l)); l->Io=*io; l->State=WinLinkSetup; l->Run=run; l->Association=assoc;
    l->Profile=t->Profile; l->IfId=t->IfId; l->BssCfg=t->BssCfg;
    l->StartMs=now; l->DeadlineMs=JoinTimeoutMs; memcpy(l->Peer,t->Bssid,6);
    l->Progress.Phase = WinJoinConfigure;
    if(!Configure(l)) {Leave(l,WinLinkRefused,now);return WinLinkOk;}
    RADIO_U8 cmd[52]={0}; RADIO_U16 n; RADIO_I32 status;
    Put32(cmd,t->SsidLength); memcpy(cmd+4,t->Ssid,t->SsidLength); memcpy(cmd+36,t->Bssid,6);
    Put32(cmd+44,1);Put16(cmd+48,t->Chanspec);
    l->State=WinLinkJoining; l->Armed=1;
    l->Progress.Phase = WinJoinSetSsid;
    WinRxTrace(l->Io.Context,l->Run,l->Association,RxTraceBegin,0,0,0,0,0,0,0);
    int replied = Command(l,SetSsid,cmd,sizeof(cmd),0,0,&n,&status);
    l->Progress.ControlReturned = (unsigned)replied;
    l->Progress.ControlStatus = status;
    if (!replied || status) {
        Leave(l,WinLinkRefused,now);
    } else {
        l->Progress.Phase = l->JoinDone ? WinJoinVerifyPeer : WinJoinWaitEvent;
    }
    return WinLinkOk; // request accepted; only Notice confirms a real association
}
void WinLinkEvent(struct WIN_LINK *l,RADIO_U64 run,const RADIO_U8 *p,RADIO_U16 n) {
    if(!l || !p || l->Run!=run || !l->Armed || n<70 || Be16(p+12)!=0x886c ||
       Be16(p+14)!=0x8001 || memcmp(p+19,"\x00\x10\x18",3) || Be16(p+22)!=1) return;
    unsigned version=Be16(p+24), header=version==1?70:72;
    if((version!=1 && version!=2) || n<header || Be32(p+44)>n-header ||
       (version==2 && (p[70]!=l->IfId || p[71]!=l->BssCfg))) return;
    RADIO_U32 type=Be32(p+28),status=Be32(p+32);
    int named=!memcmp(p+48,l->Peer,6);
    int anonymous=ZeroMac(p+48);
    if(!named && !anonymous) return;
    RecordJoinEvent(l,type,status,Be32(p+36),Be16(p+26),named);
    // SET_SSID can have no addr. Then it is only a wakeup; GET_BSSID and the
    // independently reported request body must still identify our chosen AP.
    if(l->State==WinLinkJoining && type==0) {
        if(status) l->Rejected=1;
        else {
            l->JoinDone=1;
            l->Progress.Phase = WinJoinVerifyPeer;
        }
    }
    if (type==16 && (Be16(p+26)&1) && !status && named) {
        l->LinkUp=1;
        if (version==2) l->ScopedLinkUp=1;
    }
    int lost=(type==5 || type==6 || type==11 || type==12 || (type==16 && !(Be16(p+26)&1)));
    int scopedJoinDown = type==16 && !(Be16(p+26)&1) && !status &&
                         version==2 && l->ScopedLinkUp;
    if (lost && (named || (anonymous && (l->State!=WinLinkJoining || scopedJoinDown)))) {
        WinRxTrace(l->Io.Context,run,l->Association,RxTraceLoss,type,status,Be32(p+36),
                   Be16(p+26),l->State,l->SentLeave,(RADIO_U32)named);
        l->Lost=1;
    }
}
static int PeerState(struct WIN_LINK *l) {
    RADIO_U8 bssid[6]; RADIO_U16 n; RADIO_I32 status;
    if(!Command(l,GetBssid,0,0,bssid,sizeof(bssid),&n,&status)) return -1;
    if(status==NotAssociated || (!status && n==6 && ZeroMac(bssid))) return 0;
    if(status || n!=6) return -1;
    return !memcmp(bssid,l->Peer,6)?1:2;
}
static int AssocInfo(struct WIN_LINK *l) {
    RADIO_U8 info[32]={0}; RADIO_U16 n;
    struct WIN_LINK_ASSOC *a=&l->Bodies;
    if(!Iovar(l,0,"assoc_info",0,0,info,sizeof(info),&n) || n<28 || Le16(info+24)) return 0;
    unsigned total[2]={Le32(info),Le32(info+4)},reassoc=Le32(info+8)&1u;
    unsigned fixed[2]={reassoc?10u:4u,6};
    if(total[0]<fixed[0] || total[1]<6 || total[0]>sizeof(a->Request) || total[1]>sizeof(a->Response)) return 0;
    memcpy(a->Request,info+12,fixed[0]);memcpy(a->Response,info+22,6);
    a->Reassociation=(RADIO_U8)reassoc;
    for(unsigned i=0;i<2;i++) {
        unsigned bytes=total[i]-fixed[i]; RADIO_U8 *out=i?a->Response:a->Request;
        // KOR12 subtracts sizeof(dot11_assoc_req/resp), and 6 additional
        // bytes for a reassociation. iovar returns only the actual IE list.
        if(bytes && (!Iovar(l,0,i?"assoc_resp_ies":"assoc_req_ies",0,0,out+fixed[i],(RADIO_U16)bytes,&n) ||
                     n!=bytes)) return 0;
        if(!i && !CheckIes(out+fixed[i],bytes,l->Profile,1)) return 0;
        if(i) {
            unsigned pos=0;
            while(pos<bytes) {
                if(bytes-pos<2 || out[fixed[i]+pos+1]>bytes-pos-2) return 0;
                pos+=2u+out[fixed[i]+pos+1];
            }
        }
    }
    a->RequestBytes=(RADIO_U16)total[0];a->ResponseBytes=(RADIO_U16)total[1];
    return 1;
}
void WinLinkTick(struct WIN_LINK *l,RADIO_U64 run,RADIO_U64 now) {
    if(!l || l->Run!=run || l->State==WinLinkIdle || l->State==WinLinkBlocked) return;
    if(l->State==WinLinkLeaving) {
        int expired=now<l->StartMs || now-l->StartMs>=l->DeadlineMs;
        if(!l->Lost && l->Armed && expired && PeerState(l)==0) l->Lost=1;
        if(l->Lost || !l->Armed || expired) {
            int path=l->Io.Path(l->Io.Context,run,l->Association,l->Peer,WinPathClose);
            if(path || expired) End(l,l->Reason,path!=1 || (l->Armed && !l->Lost));
        }
        return;
    }
    if(l->Lost || l->Rejected) {Leave(l,l->Lost?WinLinkLost:WinLinkRefused,now);return;}
    if(l->State==WinLinkJoining || l->State==WinLinkStartingPath) {
        if(now<l->StartMs || now-l->StartMs>=l->DeadlineMs) {Leave(l,WinLinkTimedOut,now);return;}
        if(l->State==WinLinkJoining) {
            if(!l->JoinDone || (l->ProbeMs && now-l->ProbeMs<100)) return;
            l->ProbeMs=now;
            int peer=PeerState(l);
            ++l->Progress.PeerChecks;
            l->Progress.PeerResult = peer;
            if(peer==0) return;
            if (peer!=1) {Leave(l,WinLinkRefused,now);return;}
            l->Progress.Phase = WinJoinVerifyBodies;
            if (!AssocInfo(l)) {Leave(l,WinLinkRefused,now);return;}
            if(l->Lost || l->Rejected) {Leave(l,WinLinkLost,now);return;}
            l->Progress.Phase = WinJoinStartPath;
            l->State=WinLinkStartingPath;
        }
        int secured=l->Profile==WinLinkPskCcmp;
        int ready=l->Io.Path(l->Io.Context,run,l->Association,l->Peer,secured?WinPathStartEapol:WinPathStartOpen);
        if(ready<0 || l->Lost || l->Rejected) {Leave(l,WinLinkDataFailed,now);return;}
        if(!ready) return;
        l->Progress.Phase = secured ? WinJoinAssociated : WinJoinOnline;
        l->State=secured?WinLinkEapol:WinLinkOnline; l->LinkAnnounced=1;
        l->StartMs=now; l->DeadlineMs=HandshakeTimeoutMs;
        l->Io.Notice(l->Io.Context,run,l->Association,WinAssociation,WinLinkOk,l->Peer,&l->Bodies);
        WinRxTrace(l->Io.Context,l->Run,l->Association,RxTraceAssociation,0,0,0,0,0,0,0);
        memset(&l->Bodies,0,sizeof(l->Bodies));
    } else if(l->State==WinLinkEapol) {
        if(now<l->StartMs || now-l->StartMs>=l->DeadlineMs) {Leave(l,WinLinkTimedOut,now);return;}
        if(!l->PortRequested) return;
        int ready=l->Io.Path(l->Io.Context,run,l->Association,l->Peer,WinPathAuthorize);
        if(ready<0 || l->Lost) {Leave(l,WinLinkDataFailed,now);return;}
        if(ready==1) {
            l->Progress.Phase = WinJoinOnline;
            l->State=WinLinkOnline;
            l->Io.Notice(l->Io.Context,run,l->Association,WinPortAuthorized,WinLinkOk,l->Peer,0);
        }
    }
}
void WinLinkDisconnect(struct WIN_LINK *l,RADIO_U64 run,RADIO_U64 assoc,RADIO_U64 now) {
    if(l && l->Run==run && l->Association==assoc) Leave(l,WinLinkCanceled,now);
}
int WinLinkAuthorize(struct WIN_LINK *l,RADIO_U64 run,RADIO_U64 assoc) {
    if(!l || l->Run!=run || l->Association!=assoc || l->State!=WinLinkEapol) return 0;
    l->PortRequested=1; return 1;
}
void WinLinkRevoke(struct WIN_LINK *l,RADIO_U64 run) {
    if(!l || l->Run!=run || l->State==WinLinkIdle || l->State==WinLinkBlocked) return;
    (void)l->Io.Path(l->Io.Context,run,l->Association,l->Peer,WinPathClose);
    End(l,WinLinkLost,1);
}
