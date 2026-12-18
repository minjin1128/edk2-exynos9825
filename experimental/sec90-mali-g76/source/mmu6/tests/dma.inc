/* SPDX-License-Identifier: GPL-2.0-only
 * No real addresses. Intercept CPU reads and both memory barriers, independently
 * check the exact six guard and four table pages before injecting corruption.
 */
#include <stdint.h>
#define PAGE_SIZE 4096u
typedef void *WDFDMAENABLER, *WDFCOMMONBUFFER;
typedef uintptr_t ULONG_PTR;
static _Alignas(4096) G76Address pool[11*512];
static struct {
    unsigned alloc,deleted,barriers,observed,vaQueries,laQueries,lengthQueries;
    unsigned reject,change,when,word;
    G76Address bus,corruption;
    int paChanged;
} dm;
static NTSTATUS WdfCommonBufferCreate(WDFDMAENABLER d, unsigned size, void *attr, WDFCOMMONBUFFER *out)
{
    assert(!m.mapped && !m.irql && !m.lock && !dm.alloc && d==&dm && !attr && size==sizeof(pool));
    ++dm.alloc;
    if(dm.reject==1) return -3;
    *out=pool;
    return 0;
}
static void WdfObjectDelete(WDFCOMMONBUFFER b)
{
    assert(!m.mapped && !m.irql && !m.lock && b==pool && dm.alloc==1 && !dm.deleted);
    for(unsigned i=0;i<11*512;++i)
        assert(pool[i]==(dm.barriers?0:0xccccccccccccccccull));
    ++dm.deleted;
}
static void *WdfCommonBufferGetAlignedVirtualAddress(WDFCOMMONBUFFER b)
{
    assert(b==pool && dm.alloc && !dm.deleted);
    ++dm.vaQueries;
    if(dm.reject==2) return NULL;
    return (char*)b+((dm.reject==3 || (dm.change==1 && dm.vaQueries==2))?8:0);
}
static PHYSICAL_ADDRESS WdfCommonBufferGetAlignedLogicalAddress(WDFCOMMONBUFFER b)
{
    assert(b==pool && dm.alloc && !dm.deleted);
    ++dm.laQueries;
    return (PHYSICAL_ADDRESS){dm.bus+((dm.change==2 && dm.laQueries==2)?4096:0)};
}
static unsigned WdfCommonBufferGetLength(WDFCOMMONBUFFER b)
{
    assert(b==pool && dm.alloc && !dm.deleted);
    ++dm.lengthQueries;
    if(dm.reject==4 || (dm.change==3 && dm.lengthQueries==2)) return sizeof(pool)-1;
    return sizeof(pool);
}
static PHYSICAL_ADDRESS MmGetPhysicalAddress(void *p)
{
    assert(dm.alloc && !dm.deleted && dm.observed<33);
    unsigned off=(dm.observed%11)*4096;
    assert(p==(char*)pool+off);
    G76Address a=dm.bus+off;
    if((int)++dm.observed==dm.paChanged) a=dm.reject==5?0x100000000ull:a+4096;
    return (PHYSICAL_ADDRESS){a};
}
static void KeMemoryBarrier(void)
{
    assert(dm.alloc && !dm.deleted && !m.lock);
    if(!dm.barriers) {
        assert(dm.observed==11);
        for (unsigned i=0;i<11;++i) {
            for(unsigned j=0;j<512;++j) {
                G76Address expected;
                if(i%2==0 || i==9)
                    expected=(i==9?0x3c9467df8790120aull:0x62797061a19fb629ull)
                             ^ ((G76Address)i<<32) ^ j;
                else if(j==(i+1)/2) expected=dm.bus+4096*(i+2)+(i==7?0x400000000004d7ull:0x403ull);
                else expected=2;
                assert(pool[i*512+j]==expected);
            }
        }
    } else {
        assert(dm.observed==33 && dm.barriers==1);
        for(unsigned i=0;i<11*512;++i) assert(!pool[i]);
    }
    if (++dm.barriers==dm.when) pool[dm.word]^=dm.corruption;
}
