// SPDX-License-Identifier: MIT
#pragma once
// Sticky observations, scoped by the existing RX run/association lock. No frame
// bytes, addresses, key material, replay counters or network identifiers persist.
enum WIFI_ATTEMPT_FACT {
    WifiM2Retired=1u<<0, WifiM3Observed=1u<<1, WifiM4Retired=1u<<2,
    WifiPtkAccepted=1u<<3, WifiGtkAccepted=1u<<4, WifiKeyFailed=1u<<5,
    WifiPortOpened=1u<<6, WifiPortFailed=1u<<7,
    WifiIp4Tx=1u<<8, WifiIp4Rx=1u<<9, WifiIp6Tx=1u<<10, WifiIp6Rx=1u<<11,
    WifiOpenProfile=1u<<12, WifiProtectedProfile=1u<<13,
    WifiAttemptFactMask=(1u<<14)-1
};

static inline unsigned WifiBe16(const unsigned char *p)
{
    return ((unsigned)p[0]<<8)|p[1];
}

// EAPOL-Key M2 wire shape from an acknowledged station transmission. The
// classifier is diagnostic only and grants no permission to the controlled port.
static inline int WifiM2Shape(const unsigned char *f, unsigned n)
{
    if (!f || n<113 || WifiBe16(f+12)!=0x888e) return 0;
    const unsigned char *e=f+14;
    unsigned body=WifiBe16(e+2);
    if (e[0]<1 || e[0]>3 || e[1]!=3 || e[4]!=2 || body<95 || body>n-18 ||
        WifiBe16(e+5)!=0x010a || WifiBe16(e+97)!=body-95) return 0;
    unsigned mic=0;
    for (unsigned i=0;i<16;++i) mic|=e[81+i];
    return mic!=0;
}

// Classify only complete L3 packets, after TX retirement or Windows RX ring
// publication. IPv6 link-local and ordinary background traffic are included.
static inline unsigned WifiIpFact(const unsigned char *frame, unsigned n, unsigned typeAt, int tx)
{
    if (!frame || typeAt>n || n-typeAt<2) return 0;
    const unsigned type=WifiBe16(frame+typeAt);
    const unsigned char *ip=frame+typeAt+2;
    const unsigned bytes=n-typeAt-2;
    if (type==0x0800 && bytes>=20 && (ip[0]>>4)==4) {
        unsigned header=4u*(ip[0]&15u), total=WifiBe16(ip+2);
        if (header>=20 && total>=header && total<=bytes) return tx?WifiIp4Tx:WifiIp4Rx;
    }
    if (type==0x86dd && bytes>=40 && (ip[0]>>4)==6 && WifiBe16(ip+4)<=bytes-40)
        return tx?WifiIp6Tx:WifiIp6Rx;
    return 0;
}
