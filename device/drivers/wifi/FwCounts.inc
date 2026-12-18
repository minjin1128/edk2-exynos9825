// SPDX-License-Identifier: MIT
// KOR12 wl_cnt_info_t, wl_cnt_wlc_t and revision-specific MACSTAT blocks.
static unsigned FwU16(const unsigned char *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}
static void FwField(FW_RX_COUNTERS *s, unsigned field, const unsigned char *p,
                    unsigned bytes, unsigned offset)
{
    if (bytes < offset + 4u) return;
    unsigned value = FwU16(p+offset) | (FwU16(p+offset+2u) << 16);
    if (value == 0xffffffffu) return; // INVALID_CNT_VAL in Samsung wlioctl.h.
    s->Values[field] = value;
    s->Valid |= 1u << field;
}
static void FwParse(const unsigned char *data, unsigned bytes, FW_RX_COUNTERS *out)
{
    // Build in a fresh record. A malformed trailing TLV invalidates the entire
    // sample, even if a preceding block contained plausible values.
    FW_RX_COUNTERS parsed = {0};
    out->Status = FwMalformed;
    if (bytes < 4) return;
    parsed.WireVersion = FwU16(data);
    out->WireVersion = parsed.WireVersion;
    if (parsed.WireVersion != 30) {
        out->Status = FwUnknownVersion;
        return;
    }
    unsigned end = 4u + FwU16(data+2);
    if (end > bytes) return;
    unsigned wlcSeen = 0;
    for (unsigned at = 4; at < end;) {
        if (end-at < 4u) return;
        unsigned type = FwU16(data+at);
        unsigned size = FwU16(data+at+2u);
        unsigned padded = (size+3u) & ~3u;
        at += 4u;
        if (padded > end-at) return;
        const unsigned char *block = data+at;
        if (type == 0x100u) {
            if (wlcSeen) return;
            wlcSeen = 1;
            FwField(&parsed,FwRxFrame,block,size,60);
            FwField(&parsed,FwRxNoBuf,block,size,76);
            FwField(&parsed,FwRxNoScb,block,size,104);
            FwField(&parsed,FwRxBadProto,block,size,108);
            FwField(&parsed,FwRxBadSrc,block,size,112);
            FwField(&parsed,FwRxBadDa,block,size,116);
            FwField(&parsed,FwRxFilter,block,size,120);
            FwField(&parsed,FwRxOverflow,block,size,124);
        } else if (type == 0x200u || type == 0x300u || type == 0x400u || type == 0x900u) {
            if (parsed.UcodeType) return;
            parsed.UcodeType = type;
            FwField(&parsed,FwRxUcast,block,size,type == 0x900u ? 76u : 100u);
            FwField(&parsed,FwRxFifoOverflow,block,size,type == 0x900u ? 256u : 180u);
        }
        at += padded;
    }
    parsed.Status = FwParsed;
    *out = parsed;
}
