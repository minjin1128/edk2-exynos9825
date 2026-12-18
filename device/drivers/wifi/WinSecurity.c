// SPDX-License-Identifier: MIT
#include "WinSecurity.h"
#include <string.h>
enum { WlcGetVar=262, WlcSetVar=263, WsecAes=4, WsecKeyBytes=164, KeyPrefix=9 };

static void Erase(void *buf, unsigned len)
{
    volatile RADIO_U8 *p=(volatile RADIO_U8 *)buf;
    while (len--) *p++=0;
}

static void Put32(RADIO_U8 *p,RADIO_U32 v)
{
    p[0]=(RADIO_U8)v; p[1]=(RADIO_U8)(v>>8);
    p[2]=(RADIO_U8)(v>>16); p[3]=(RADIO_U8)(v>>24);
}

static int IsOwner(const WIN_SEC_STATE *s,RADIO_U64 run,RADIO_U64 assoc)
{
    return s && run && assoc && s->Run==run && s->Association==assoc &&
           s->Io.Owns && s->Io.Owns(s->Io.Context,run,assoc)==1;
}

static int Fail(WIN_SEC_STATE *s)
{
    s->Faulted=1; s->OsAuthorized=0; return -1;
}

static int Var(WIN_SEC_STATE *s,const char *name,int set,RADIO_U32 *word)
{
    RADIO_U8 command[32]={0},out[32]={0};
    unsigned n=(unsigned)strlen(name)+1u;
    if (n+4u>sizeof(command)) return 0;
    memcpy(command,name,n);
    if (set) { Put32(command+n,*word); n+=4; }
    RADIO_U16 actual=0; RADIO_I32 fw=0;
    if (s->Io.Exchange(s->Io.Context,s->Run,set?WlcSetVar:WlcGetVar,command,(RADIO_U16)n,
                       set?0:out,set?0:sizeof(out),&actual,&fw)!=1 || fw!=0) return 0;
    if (!set) {
        if (actual<4 || actual>sizeof(out)) return 0;
        *word=(RADIO_U32)out[0]|((RADIO_U32)out[1]<<8)|
              ((RADIO_U32)out[2]<<16)|((RADIO_U32)out[3]<<24);
    }
    return 1;
}

int WinSecBind(WIN_SEC_STATE *s,const WIN_SEC_IO *ops,RADIO_U64 run,RADIO_U64 assoc,
               const RADIO_U8 peer[6])
{
    static const RADIO_U8 zero[6]={0};
    if (!s || !ops || !ops->Exchange || !ops->Secret || !ops->Owns || !ops->KeyDigest ||
        !ops->ExchangeReady || !ops->CutRx || !run || !assoc || !peer || (peer[0]&1) ||
        !memcmp(peer,zero,6) || ops->Owns(ops->Context,run,assoc)!=1) return 0;
    if (s->Run) return IsOwner(s,run,assoc) && !s->Faulted && s->PrivacyConfirmed &&
                       !memcmp(s->Peer,peer,6);
    s->Io=*ops; s->Run=run; s->Association=assoc; memcpy(s->Peer,peer,6);
    RADIO_U32 restrictRx=1, ciphers=0;
    if (!Var(s,"wsec",0,&ciphers) || (ciphers&7u)!=WsecAes ||
        !Var(s,"wsec_restrict",1,&restrictRx)) return Fail(s);
    restrictRx=0;
    if (!Var(s,"wsec_restrict",0,&restrictRx) || restrictRx!=1 ||
        !IsOwner(s,run,assoc)) return Fail(s);
    s->PrivacyConfirmed=1; return 1;
}

static int WriteKey(WIN_SEC_STATE *s,int pairwise,RADIO_U8 index,const RADIO_U8 *key,
                    const RADIO_U8 *seq)
{
    // wl_wsec_key_t, KOR12 bcmdhd_101_16. All padding on the wire must be zero.
    RADIO_U8 command[KeyPrefix+WsecKeyBytes]={0};
    memcpy(command,"wsec_key",KeyPrefix);
    RADIO_U8 *body=command+KeyPrefix;
    Put32(body,index);
    if (pairwise) memcpy(body+156,s->Peer,6);
    else Put32(body+116,2); // WL_PRIMARY_KEY
    if (key) {
        Put32(body+4,16); memcpy(body+8,key,16); Put32(body+112,4);
        if (seq) { Put32(body+132,1); memcpy(body+140,seq+2,4); memcpy(body+144,seq,2); }
    }
    RADIO_U16 actual=0; RADIO_I32 fw=0;
    int result=s->Io.Secret(s->Io.Context,s->Run,WlcSetVar,command,(RADIO_U16)sizeof(command),
                            0,0,&actual,&fw);
    Erase(command,sizeof(command));
    return result==1 && fw==0;
}

int WinSecKey(WIN_SEC_STATE *s,RADIO_U64 run,RADIO_U64 assoc,const RADIO_U8 peer[6],
              int pairwise,RADIO_U8 index,const RADIO_U8 *key,const RADIO_U8 *seq)
{
    if (!IsOwner(s,run,assoc) || s->Faulted || !s->PrivacyConfirmed || !peer ||
        memcmp(peer,s->Peer,6) || (pairwise!=0 && pairwise!=1) || index>3 ||
        (pairwise && index!=0) || (!key && seq)) return 0;
    WIN_SEC_SLOT *slot=pairwise?&s->Pairwise:&s->Group[index];
    RADIO_U8 hash[32]={0};
    if (key) {
        if (s->Io.KeyDigest(s->Io.Context,key,hash)!=1) { Erase(hash,sizeof(hash)); return Fail(s); }
        if (slot->Seen && !memcmp(hash,slot->Digest,sizeof(hash))) {
            // An identical retry must never restart the firmware's packet number.
            if (pairwise && slot->Installed && s->HaveM3) s->KeyForM3=1;
            Erase(hash,sizeof(hash)); return slot->Installed ? 1:0;
        }
    } else if (!slot->Installed) return 1;
    if (s->Io.ExchangeReady(s->Io.Context,run,assoc)!=1 || !WriteKey(s,pairwise,index,key,seq) ||
        !IsOwner(s,run,assoc) || s->Io.CutRx(s->Io.Context,run,assoc)!=1) {
        Erase(hash,sizeof(hash)); return Fail(s);
    }
    if (key) {
        memcpy(slot->Digest,hash,sizeof(hash)); slot->Seen=1;
    }
    slot->Installed=(RADIO_U8)(key!=0);
    if (pairwise) { s->KeyForM3=(RADIO_U8)(key && s->HaveM3); if (!key) s->OsAuthorized=0; }
    Erase(hash,sizeof(hash));return 1;
}

static unsigned Be16(const RADIO_U8 *b) { return ((unsigned)b[0]<<8)|b[1]; }

// IEEE 802.1X EAPOL-Key descriptor 2, WPA2 PSK/CCMP HMAC-SHA1-128.
// The Windows supplicant verifies the MIC. Only the replay counter is retained.
static int HandshakeFrame(WIN_SEC_STATE *s,RADIO_U64 run,RADIO_U64 assoc,
                          const RADIO_U8 *frame,RADIO_U16 n,int tx)
{
    if (!IsOwner(s,run,assoc) || s->Faulted || !s->PrivacyConfirmed || !frame || n<113 ||
        memcmp(frame+(tx?0:6),s->Peer,6) || frame[12]!=0x88 || frame[13]!=0x8e) return 0;
    const RADIO_U8 *p=frame+14;
    unsigned body=Be16(p+2);
    if (p[0]<1 || p[0]>3 || p[1]!=3 || p[4]!=2 || body<95 || body>(unsigned)n-18 ||
        Be16(p+97)!=body-95) return 0;
    unsigned info=Be16(p+5);
    // Reserved, SMK, request and error bits aren't handshake key messages.
    if ((info & 0xec37u)!=2) return 0;
    unsigned flags=info & 0x13c8u;
    unsigned mic=0;
    for (unsigned j=0;j<16;++j) mic|=p[81+j];
    if (!mic) return 0;
    if (!tx) {
        if ((flags & 0x03c8u)!=0x03c8u) return 0;
        int delta=s->HaveM3?memcmp(p+9,s->Replay,8):1;
        if (delta<0) return 0;
        if (delta>0) {
            memcpy(s->Replay,p+9,8); s->HaveM3=1; s->HaveM4=0; s->KeyForM3=0; s->OsAuthorized=0;
        }
        return 1;
    }
    if (flags!=0x0308 || !s->HaveM3 || memcmp(p+9,s->Replay,8) || body!=95) return 0;
    s->HaveM4=1;return 1;
}

int WinSecObserveEapolRx(WIN_SEC_STATE *s,RADIO_U64 run,RADIO_U64 assoc,
                         const RADIO_U8 *frame,RADIO_U16 n)
{
    return HandshakeFrame(s,run,assoc,frame,n,0);
}

int WinSecObserveEapolTxDone(WIN_SEC_STATE *s,RADIO_U64 run,RADIO_U64 assoc,
                             const RADIO_U8 *frame,RADIO_U16 n)
{
    return HandshakeFrame(s,run,assoc,frame,n,1);
}

int WinSecPort(WIN_SEC_STATE *s,RADIO_U64 run,RADIO_U64 assoc,const RADIO_U8 peer[6],int open)
{
    if (!IsOwner(s,run,assoc) || s->Faulted || !s->PrivacyConfirmed || !peer ||
        memcmp(peer,s->Peer,6) || (open!=0 && open!=1)) return 0;
    if (!open) { s->OsAuthorized=0; return 1; }
    if (!s->HaveM3 || !s->HaveM4 || !s->KeyForM3 || !s->Pairwise.Installed) return 0;
    if (s->OsAuthorized) return 1;
    if (s->Io.CutRx(s->Io.Context,run,assoc)!=1) return Fail(s);
    s->OsAuthorized=1;return 1;
}

int WinSecCanData(const WIN_SEC_STATE *s,RADIO_U64 run,RADIO_U64 assoc,int group)
{
    if (!IsOwner(s,run,assoc) || s->Faulted || !s->PrivacyConfirmed ||
        !s->OsAuthorized || !s->Pairwise.Installed) return 0;
    return !group || s->Group[0].Installed || s->Group[1].Installed ||
           s->Group[2].Installed || s->Group[3].Installed;
}

void WinSecForget(WIN_SEC_STATE *s)
{
    if (s) Erase(s,sizeof(*s));
}

int WinSecClose(WIN_SEC_STATE *s,RADIO_U64 run,RADIO_U64 assoc)
{
    if (!IsOwner(s,run,assoc)) return 0;
    s->OsAuthorized=0;
    if (s->Faulted) return -1;
    if (s->Pairwise.Installed && WinSecKey(s,run,assoc,s->Peer,1,0,0,0)!=1) return Fail(s);
    for (RADIO_U8 i=0;i<4;++i)
        if (s->Group[i].Installed && WinSecKey(s,run,assoc,s->Peer,0,i,0,0)!=1) return Fail(s);
    WinSecForget(s);return 1;
}
