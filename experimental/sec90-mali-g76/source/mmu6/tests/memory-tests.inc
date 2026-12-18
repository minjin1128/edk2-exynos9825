/* Exercise the exact Memory.h from the kernel build with simulated KMDF. */
static G76Report *trial(void)
{
    memset(&dm,0,sizeof(dm));
    memset(&c,0,sizeof(c));
    memset(pool,0xcc,sizeof(pool));
    c.Dma=&dm; c.Prepared=1; c.Online=1; c.MmuOnline=1; c.JobOnline=1;
    dm.bus=0x80100000;
    G76Report *r=&c.Last;
    r->Result=G76_MEASURED;
    r->Complete=1;
    r->Id=G76_ID;
    r->Phase=G76_DONE;
    r->AfterJobAs.Empty=r->AfterJobAs.Valid=r->Plan.LegacyMask=255;
    r->AfterJobMmu.Valid=511;
    r->Plan.JobQuiet=r->Plan.AsMatched=r->Plan.SlotBit=1;
    r->Plan.Blocked=31;
    r->Test.Claimed=r->Test.Drained=1;
    r->Job.Claimed=r->Job.Drained=r->Job.PostChecked=1;
    r->Irq.Claimed=1;
    r->Irq.AckChecked=1;
    r->Irq.CapsValid=1;
    r->Irq.MemFeatures=0x301;
    r->Irq.MmuFeatures=0x2830;
    r->Irq.AsPresent=0xff;
    r->Irq.JsPresent=7;
    return r;
}
static void expect(unsigned result)
{
    QualifyMemory(&c);
    G76Report *r=&c.Last;
    assert(r->Memory.Result==result);
    if(result==MP_VERIFIED || result==MP_WIPE)
        assert(r->Walk.Built && r->Walk.Verified && r->Walk.Boundary==3 && r->Walk.Levels==15);
    if(result<MP_MISMATCH)assert(!r->Walk.Built);
    assert(dm.alloc==(result>=MP_ALLOC) && r->Memory.Built==(result>=MP_CHANGED));
    unsigned hold=(result==MP_MISMATCH || result==MP_CHANGED || result==MP_WIPE);
    assert(r->Memory.Quarantined==hold);
    assert(dm.deleted==(!hold && result>=MP_RANGE) && r->Memory.DeleteRequested==dm.deleted);
    assert(dm.barriers==(unsigned)(result>=MP_CHANGED)+(result>=MP_WIPE));
    if(result==MP_MISMATCH || result==MP_WIPE)
        assert((result==MP_MISMATCH?r->Memory.CheckedPages:r->Memory.ClearedPages)==(0x7ffu ^ (1u<<(dm.word/512))));
    ++cases;
}
static unsigned memoryTests(void)
{
    unsigned start=cases; memset(&m,0,sizeof(m));
    for(unsigned i=0;i<22;++i){
        G76Report *r=trial();
        switch(i) {
        case 0:r->Result=G76_FAULT;break;
        case 1:r->Complete=0;break;
        case 2:r->Phase=G76_IDLE;break;
        case 3:r->Irq.Claimed=0;break;
        case 4:r->Irq.AckChecked=0;break;
        case 5:r->Irq.Error=1;break;
        case 6:c.Online=0;break;
        case 7:c.InFlight=1;break;
        case 8:c.Prepared=0;break;
        case 9:c.Mapping[2]=&c;break;
        case 10:c.MmuFlight=1;break;
        case 11:c.MmuOnline=0;break;
        case 12:r->Test.Claimed=0;break;
        case 13:r->Test.Drained=0;break;
        case 14:r->Test.Error=IRQ_LATE;break;
        case 15:c.JobOnline=0;break;
        case 16:c.JobFlight=1;break;
        case 17:r->Job.Claimed=0;break;
        case 18:r->Job.Drained=0;break;
        case 19:r->Job.PostChecked=0;break;
        case 20:c.Mapping[5]=&c;break;
        default:r->Job.Error=IRQ_LATE;
        }
        expect(MP_NOT_RUN);
    }
    for(unsigned i=0;i<6;++i) {
        G76Report *r=trial();
        switch(i){
        case 0:r->Id++;break;case 1:r->Irq.MemFeatures++;break;
        case 2:r->Irq.MmuFeatures++;break;case 3:r->Irq.AsPresent--;break;
        case 4:r->Irq.JsPresent--;break;default:r->Irq.CapsValid=0;
        }
        expect(MP_CAPS);
    }
    trial(); c.DmaStatus=-1; expect(MP_ADAPTER);
    trial(); c.Dma=NULL; expect(MP_ADAPTER);
    for(unsigned i=1;i<=4;++i){trial();dm.reject=i;expect(i==1?MP_ALLOC:MP_RANGE);}
    G76Address base[]={0,1,4095,4096,0xffff5000,0xffff6000,0x100000000,~0ull};
    for(unsigned i=0;i<8;++i){trial();dm.bus=base[i];expect(i==3 || i==4?MP_VERIFIED:MP_RANGE);}
    for(unsigned i=1;i<=3;++i){trial();dm.change=i;expect(MP_CHANGED);}
    for(int i=1;i<=22;++i){
        trial(); dm.paChanged=i;
        expect(i>11?MP_CHANGED:MP_MAPPING);
        trial(); dm.paChanged=i; dm.reject=5;
        expect(i>11?MP_CHANGED:MP_MAPPING);
    }
    for(unsigned i=0;i<11*512;++i) for(unsigned j=1;j<=2;++j) {
        trial(); dm.word=i; dm.corruption=1ull<<(i%64); dm.when=j;
        expect(j==1?MP_MISMATCH:MP_WIPE);
    }
    for(unsigned n=1;n<=4;++n)for(unsigned bit=0;bit<64;++bit){
        trial();dm.word=(2*n-1)*512+n;dm.when=1;dm.corruption=1ull<<bit;
        expect(MP_MISMATCH);
        assert(!c.Last.Walk.Verified && c.Last.Walk.Mismatch==(1u<<(n-1)));
    }
    for(unsigned i=0;i<4;++i) {
        unsigned slots[]={7*512+3,7*512+5,9*512,10*512-1};
        trial();dm.word=slots[i];dm.when=1;dm.corruption=1;
        expect(MP_MISMATCH);
        assert(!c.Last.Walk.Verified && c.Last.Walk.Mismatch==(i<2?32u:16u));
    }
    /* Admission is closed on inconsistent reports and on every suggestion
     * of a live AS action or a replay, even with a valid IRQ prefix. */
    for(unsigned i=0;i<23;++i) {
        G76Report *r=trial();
        switch(i) {
        case 0:r->AfterJobAs.Valid=127;break;
        case 1:r->AfterJobAs.Modes=2;break;
        case 2:r->AfterJobMmu.Status[4]=1;break;
        case 3:r->AfterJobMmu.Fault[7]=1;break;
        case 4:r->AfterJobMmu.Pending=1;break;
        case 5:r->AfterJobAs.CfgExtra=1;break;
        case 6:r->Plan.UnmappedMask=8;break;
        case 7:r->Plan.SlotBit=3;break;
        case 8:r->Plan.OwnerProof=1;break;
        case 9:r->Plan.RootWrites=1;break;
        case 10:r->Plan.Restored=1;break;
        case 11:r->Plan.UnmappedWrites=1;break;
        case 12:r->Plan.UnmappedVerified=1;break;
        case 13:r->Plan.RootVerified=1;break;
        case 14:r->Plan.Blocked=0;break;
        case 15:r->Plan.AsMatched=0;break;
        case 16:r->Plan.JobQuiet=0;break;
        case 17:r->Plan.CpuPlan=1;break;
        case 18:r->Plan.LegacyMask=254;break;
        case 19:r->AfterJobMmu.Valid=255;break;
        case 20:r->AfterJobAs.Lock=2;break;
        case 21:r->AfterJobAs.Table=128;break;
        default:r->AfterJobAs.Unstable=64;
        }
        expect(MP_NOT_RUN);
    }
    for(int i=23;i<=33;++i) {
        G76Report *r=trial();dm.paChanged=i;
        QualifyMemory(&c);
        assert(r->Plan.AsError==5 && r->Plan.AsDetail==(1u<<(i-23)) && r->Plan.CpuRestore &&
            !r->Plan.GuardVerified && r->Memory.Result==MP_CHANGED && r->Memory.Quarantined &&
            !dm.deleted && dm.barriers==1);++cases;
    }
    {
        G76Report *r=trial();
        G76Shadow shadow[8]={{0}};
        shadow[0].Root=dm.bus+4096;shadow[0].Config=G76_MODEL_MAP;shadow[0].Attr=G76_MODEL_ATTR;
        dm.observed=11;dm.alloc=1;BuildPages(pool,dm.bus);
        assert(ModelWalk(shadow,pool,dm.bus));
        for(unsigned i=0;i<64;i++) {
            G76Address bit=1ull<<i;
            shadow[0].Root^=bit;assert(!ModelWalk(shadow,pool,dm.bus));shadow[0].Root^=bit;
            shadow[0].Config^=bit;assert(!ModelWalk(shadow,pool,dm.bus));shadow[0].Config^=bit;
            shadow[0].Attr^=bit;assert(!ModelWalk(shadow,pool,dm.bus));shadow[0].Attr^=bit;
            for(unsigned j=0;j<4;j++)for(unsigned a=0;a<3;a++) {
                unsigned k=(2*j+1)*512+j+a;
                pool[k]^=bit;assert(!ModelWalk(shadow,pool,dm.bus));pool[k]^=bit;
            }
            for(unsigned j=1;j<8;j++){
                shadow[j].Root=bit;
                assert(!ModelBank(shadow,0,0,G76_MODEL_MAP,dm.bus+4096,G76_MODEL_ATTR));
                shadow[j].Root=0;
            }
            ++cases;
        }
        pool[9*512+256]^=1;
        assert(!Rehearse(r,pool,dm.bus) && r->Plan.CpuAttach && !r->Plan.CpuWalk &&
            r->Plan.CpuDetach && r->Plan.CpuRestore && !r->Plan.GuardVerified);
        assert(!Rehearse(r,pool,dm.bus));++cases;
    }
    return cases-start;
}
