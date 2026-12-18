/* SPDX-License-Identifier: MIT. Shared little-endian EDK2 / Windows ARM64 ABI. */
#ifndef N976N_A55_GRANT_H
#define N976N_A55_GRANT_H
#define A55_GRANT_MAGIC 0x31465741u /* AWF1 */
#define A55_GRANT_GUARD 0x31544e4152473541ULL
enum { A55Prepared=1, A55Released, A55Claimed, A55Poisoned };
typedef struct {
    unsigned int magic, version, bytes, page_address;
    unsigned int channel_mask, processors, base_khz, peak_khz;
    unsigned int up_sequence, down_sequence, fv_offset, rate_descriptor;
    unsigned int crc32;
    volatile unsigned int state;
} A55Grant;

static inline unsigned int A55GrantCrc(const A55Grant *g)
{
    const unsigned char *data=(const unsigned char *)g;
    unsigned int crc=~0u;
    for (unsigned int i=0; i<12*sizeof(unsigned int); ++i) {
        crc ^= data[i];
        for (unsigned int bit=0; bit<8; ++bit)
            crc=(crc>>1) ^ ((0u-(crc&1u)) & 0xedb88320u);
    }
    return ~crc;
}

static inline int A55GrantValid(const A55Grant *g, unsigned int address)
{
    return g && g->magic==A55_GRANT_MAGIC && g->version==1 && g->bytes==sizeof(*g) &&
        address>=0x92001000u && address<0x95fde000u && !(address&4095u) &&
        g->page_address==address && g->processors==4 && g->channel_mask==0x201 &&
        g->base_khz==1053000 && g->peak_khz==1950000 && g->up_sequence>=1 &&
        g->up_sequence<=63 && g->down_sequence>=1 && g->down_sequence<=63 &&
        g->up_sequence!=g->down_sequence && g->fv_offset && !(g->fv_offset&3u) &&
        g->fv_offset<=0x30000u-8192 && g->rate_descriptor && !(g->rate_descriptor&3u) &&
        g->rate_descriptor<=0x30000u-72 && g->crc32==A55GrantCrc(g);
}
#endif
