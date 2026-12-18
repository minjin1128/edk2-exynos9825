/* SPDX-License-Identifier: GPL-2.0
 * G76J only. Derived from MMU6 and Samsung bv_r32p1 JM. See NOTICE.
 * A single serialized D0 callback. No reset request or DVFS.
 */
#include "Probe.h"
#define R(w,o) io->read(io->ctx,(w),(o))
#define G(o) R(G76_GPU,(o))

int G76Resource(unsigned index, G76Address raw, G76Address translated, G76Word rawBytes, G76Word bytes)
{
    return index<G76_WINDOWS && raw==G76Pa[index] && translated==raw &&
           rawBytes==G76Len[index] && bytes==G76Len[index];
}

int G76Permitted(unsigned offset, G76Word value)
{
    switch(offset) {
    case 0x190: return value==1;
    case 0x180: case 0x1c0: return value==G76_SHADERS;
    case 0x24: return value==G76_RESET_IRQ || (value && !(value & ~G76_POWER_IRQ));
    default: return 0;
    }
}

int G76Domain(const G76Io *io)
{
    return R(G76_PMU,G76_EMBEDDED_CONFIG)==1 && R(G76_PMU,G76_EMBEDDED_STATUS)==1 &&
           R(G76_PMU,G76_DOMAIN_CONFIG)==1 && R(G76_PMU,G76_DOMAIN_STATUS)==1;
}

int G76Clock(const G76Io *io)
{
    return G76Domain(io) && R(G76_CMU,G76_PCLK_GATE)==G76_GATE_ON &&
           R(G76_CMU,G76_GPU_GATE)==G76_GATE_ON &&
           (R(G76_TOP,0x140)&~0x20000000u)==0x80600412u && R(G76_TOP,0x148)==0x10000001u;
}

static int Idle(const G76Io *io)
{
    unsigned i,j;
    static const unsigned regs[]={0,4,8,12,16,20,28,40,48,52};
    if(!G76Clock(io) || G(0)!=G76_ID || G(0x34) || G(0x3c) || G(0x28) || G(0x2c) ||
       R(G76_JOB,0) || R(G76_JOB,8) || R(G76_JOB,12) || R(G76_JOB,16) ||
       R(G76_MMU,0) || R(G76_MMU,8) || R(G76_MMU,12)) return 0;
    for(i=0;i<3;++i)
        if(R(G76_JOB,0x824+128*i) || R(G76_JOB,0x860+128*i)) return 0;
    for(i=0;i<8;++i) {
        if(!G76Domain(io)) return 0;
        for(j=0;j<sizeof(regs)/sizeof(regs[0]);++j) {
            unsigned v=R(G76_MMU,0x400+64*i+regs[j]);
            if(v && !(regs[j]==48 && v==1)) return 0;
        }
    }
    return 1;
}

static int Ready(const G76Io *io,unsigned tiler,unsigned shader)
{
    unsigned i;
    if(!G76Clock(io) || G(0)!=G76_ID || G(0x34) || G(0x3c) || G(0x28) || G(0x2c)) return 0;
    for(i=0;i<=32;i+=16)
        if(G(0x140+i)!=(i?tiler:shader) || G(0x144+i) || G(0x200+i) ||
           G(0x204+i) || G(0x240+i) || G(0x244+i)) return 0;
    return 1;
}

int G76Preflight(const G76Io *io)
{
    unsigned raw;
    if(!Ready(io,0,0) || G(0x100)!=G76_SHADERS || G(0x104) || G(0x110)!=1 ||
       G(0x114) || G(0x120)!=1 || G(0x124) || G(16)!=0x301 || G(20)!=0x2830 ||
       G(24)!=255 || G(28)!=7 || G(0xc0)!=0x20e || !Idle(io)) return 0;
    raw=G(0x20);
    return !raw || raw==G76_RESET_IRQ;
}

static int Power(const G76Io *io,unsigned reg,unsigned value,unsigned shader)
{
    unsigned i;
    G76Address start,now;
    if(!io->write(io->ctx,reg,value)) return 0;
    start=io->now();
    for(i=0;i<512;++i) {
        unsigned raw;
        if(!G76Clock(io) || G(0)!=G76_ID || G(0x3c) || G(0x28) || G(0x2c) ||
           (G(0x20)&~G76_POWER_IRQ)) return 0;
        now=io->now();
        if(now<start || now-start>200000ull) return 0;
        if(Ready(io,1,shader)) {
            raw=G(0x20);
            if(raw && ((raw&~G76_POWER_IRQ) || !io->write(io->ctx,0x24,raw))) return 0;
            return Ready(io,1,shader) && !G(0x20);
        }
        io->wait();
    }
    return 0;
}

int G76Acquire(const G76Io *io)
{
    if(!G76Preflight(io)) return 0;
    if(G(0x20)==G76_RESET_IRQ && !io->write(io->ctx,0x24,G76_RESET_IRQ)) return 0;
    return Ready(io,0,0) && !G(0x20) && Power(io,0x190,1,0) &&
           Idle(io) && !G(0x20) && Power(io,0x180,G76_SHADERS,G76_SHADERS);
}

/* Called only after a fresh cache completion, AS0 detach and JOB ACK.
 * Keep TILER and L2 up (1485982). Never switch them off directly. */
int G76Retire(const G76Io *io)
{
    return Ready(io,1,G76_SHADERS) && !G(0x20) &&
           Power(io,0x1c0,G76_SHADERS,0) && Ready(io,1,0) && !G(0x20);
}
