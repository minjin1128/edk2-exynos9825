#include "CxState.h"

template<class T> static NTSTATUS Identity(WIN_DEV *d,const T &wire,CX_WIN_KEY &key)
{
    const auto &info=wire.CipherKeyTypeInfo;
    if(info.CipherAlgorithm!=WDI_CIPHER_ALGO_CCMP || info.Static || wire.Optional.LinkId_IsPresent)
        return STATUS_NOT_SUPPORTED;
    key.Pairwise=info.KeyType==WDI_CIPHER_KEY_TYPE_PAIRWISE_KEY;
    if(!key.Pairwise && info.KeyType!=WDI_CIPHER_KEY_TYPE_GROUP_KEY) return STATUS_NOT_SUPPORTED;
    if(info.Direction!=WDI_CIPHER_KEY_DIRECTION_BOTH &&
       (key.Pairwise || info.Direction!=WDI_CIPHER_KEY_DIRECTION_INBOUND)) return STATUS_NOT_SUPPORTED;
    const ULONG index=wire.Optional.CipherKeyID_IsPresent?wire.CipherKeyID.CipherKeyID:0;
    if(index>3 || (key.Pairwise && index!=0) || (!key.Pairwise && !wire.Optional.CipherKeyID_IsPresent))
        return STATUS_INVALID_PARAMETER;
    key.Index=static_cast<UCHAR>(index);
    if(wire.Optional.PeerMacAddress_IsPresent) {
        static const UCHAR broadcast[6]={255,255,255,255,255,255}, zero[6]={};
        const UCHAR *peer=wire.PeerMacAddress.Address;
        const bool wildcard=RtlCompareMemory(peer,broadcast,6)==6 || RtlCompareMemory(peer,zero,6)==6;
        if(RtlCompareMemory(peer,d->Peer,6)!=6 && (key.Pairwise || !wildcard)) return STATUS_INVALID_PARAMETER;
    }
    return STATUS_SUCCESS;
}

NTSTATUS CxWinKeys(WIN_DEV *d,BOOLEAN add,const UCHAR *bytes,ULONG length)
{
    if(!d->Port.Keys || !d->Association || !d->Associated || d->Profile!=WinLinkPskCcmp)
        return STATUS_INVALID_DEVICE_STATE;
    CX_WIN_KEY keys[5]{}; // one PTK, four on-wire GTK indices per association
    ULONG count=0,seen=0;
    NTSTATUS st=STATUS_INVALID_PARAMETER;
    if(add) {
        WDI_SET_ADD_CIPHER_KEYS_PARAMETERS p{};
        if(ParseWdiSetAddCipherKeys(length,bytes,&d->Tlv,&p)!=NDIS_STATUS_SUCCESS) return st;
        count=p.SetCipherKey.ElementCount;
        if(count && count<=ARRAYSIZE(keys)) {
            st=STATUS_SUCCESS;
            for(ULONG i=0;i<count && NT_SUCCESS(st);++i) {
                const auto &wire=p.SetCipherKey.pElements[i]; auto &k=keys[i];
                st=Identity(d,wire,k);
                if(!NT_SUCCESS(st)) break;
                if(!wire.Optional.CCMPKey_IsPresent || wire.CCMPKey.ElementCount!=16 ||
                   wire.Optional.GCMPKey_IsPresent || wire.Optional.TKIPInfo_IsPresent ||
                   wire.Optional.WEPKey_IsPresent || wire.Optional.BIPKey_IsPresent ||
                   wire.Optional.IHVKey_IsPresent || wire.Optional.GCMP_256Key_IsPresent ||
                   wire.Optional.BIP_GMAC_256Key_IsPresent) { st=STATUS_INVALID_PARAMETER; break; }
                k.Present=TRUE;
                RtlCopyMemory(k.Key,wire.CCMPKey.pElements,16);
                k.HasRsc=wire.Optional.ReceiveSequenceCount_IsPresent;
                if(k.HasRsc) RtlCopyMemory(k.Rsc,wire.ReceiveSequenceCount.ReceiveSequenceCount,6);
            }
        }
        CleanupParsedWdiSetAddCipherKeys(&p);
    } else {
        WDI_SET_DELETE_CIPHER_KEYS_PARAMETERS p{};
        if(ParseWdiSetDeleteCipherKeys(length,bytes,&d->Tlv,&p)!=NDIS_STATUS_SUCCESS) return st;
        count=p.CipherKeyInfo.ElementCount;
        if(count && count<=ARRAYSIZE(keys)) {
            st=STATUS_SUCCESS;
            for(ULONG i=0;i<count && NT_SUCCESS(st);++i) st=Identity(d,p.CipherKeyInfo.pElements[i],keys[i]);
        }
        CleanupParsedWdiSetDeleteCipherKeys(&p);
    }
    for(ULONG i=0;i<count && NT_SUCCESS(st);++i) {
        ULONG bit=1u<<(keys[i].Pairwise?4:keys[i].Index);
        if(seen&bit) st=STATUS_INVALID_PARAMETER;
        seen|=bit;
    }
    if(NT_SUCCESS(st)) st=d->Port.Keys(d->Device,d->Run,d->Association,d->Peer,keys,count);
    if(NT_SUCCESS(st)) {
        for(ULONG i=0;i<count;++i) if(keys[i].Pairwise) d->Pairwise=keys[i].Present;
    }
    RtlSecureZeroMemory(keys,sizeof(keys));
    return st;
}
