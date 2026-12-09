/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include "LoadPolicy.h"

static A55LoadSample initial(void)
{
    return (A55LoadSample){1,1,4,0,0,0,100};
}

static void step(A55LoadSample *sample, unsigned busy, unsigned ms)
{
    uint64_t total = (uint64_t)ms * 10000 * A55_MEMBERS;
    uint64_t idle = total * (100 - busy) / 100;
    sample->idle += idle;
    sample->kernel += idle + (total-idle)/2;
    sample->user += total-idle-(total-idle)/2;
}

static uint32_t feed(A55LoadState *s, A55LoadSample *p, uint64_t *t, unsigned pct)
{
    *t += 500;
    step(p, pct, 500);
    return A55LoadUpdate(s,p,*t);
}

int main(void)
{
    _Static_assert(sizeof(A55LoadSample)==56,"ABI");
    A55LoadState s;
    A55LoadReset(&s);
    A55LoadSample p = initial();
    uint64_t t=0;
    assert(A55LoadTarget(&s,t)==1053);
    assert(A55LoadUpdate(&s,&p,t)==1053 && !s.valid);
    assert(feed(&s,&p,&t,25)==1053 && s.valid);
    assert(feed(&s,&p,&t,25)==1456 && s.busy_percent==25);
    assert(feed(&s,&p,&t,95)==1456);
    assert(feed(&s,&p,&t,95)==1950);
    assert(A55LoadTarget(&s,t+1250)==1950);
    assert(A55LoadTarget(&s,t+1251)==1053);
    assert(A55LoadTarget(&s,t-1)==1053);

    /* Each configured OS limit intersects the actual OPPs. */
    p.max_percent=90;
    assert(feed(&s,&p,&t,95)==1742);
    p.max_percent=82;
    assert(feed(&s,&p,&t,95)==1586);
    p.max_percent=60;
    assert(feed(&s,&p,&t,95)==1157);
    p.max_percent=59;
    assert(feed(&s,&p,&t,95)==1053);
    p.max_percent=0;
    assert(feed(&s,&p,&t,95)==1053);
    p.max_percent=100;
    assert(feed(&s,&p,&t,100)==1053);
    assert(feed(&s,&p,&t,100)==1950);
    assert(feed(&s,&p,&t,1)==1053);

    assert(feed(&s,&p,&t,95)==1053);
    assert(feed(&s,&p,&t,45)==1742);
    assert(feed(&s,&p,&t,100)==1742);
    assert(feed(&s,&p,&t,100)==1950);
    /* Delayed/suspended, burst, repeated, regressed, implausible clocks. */
    t+=3000; step(&p,100,3000); assert(A55LoadUpdate(&s,&p,t)==1053 && !s.valid);
    t++; step(&p,100,1); assert(A55LoadUpdate(&s,&p,t)==1053 && !s.valid);
    t+=500; assert(A55LoadUpdate(&s,&p,t)==1053 && !s.valid);
    assert(feed(&s,&p,&t,100)==1053); assert(feed(&s,&p,&t,100)==1950);
    --p.kernel; t+=500; assert(A55LoadUpdate(&s,&p,t)==1053 && !s.valid);
    p.user=(uint64_t)-1; t+=500; assert(A55LoadUpdate(&s,&p,t)==1053 && !s.valid);
    assert(A55LoadUpdate(&s,&p,t-5)==1053 && !s.valid);
    /* Invalid topology, corrupt packet, impossible idle delta, close + next client. */
    p=initial(); p.group_count=2;
    assert(A55LoadUpdate(&s,&p,t)==1053 && !s.primed);
    p=initial(); p.active_count=8; assert(A55LoadUpdate(&s,&p,t)==1053 && !s.primed);
    p=initial(); p.version=0; assert(A55LoadUpdate(&s,&p,t)==1053 && !s.primed);
    p=initial(); p.max_percent=101; assert(A55LoadUpdate(&s,&p,t)==1053 && !s.primed);
    p=initial(); p.idle=1; assert(A55LoadUpdate(&s,&p,t)==1053 && !s.primed);
    p=initial(); p.kernel=1000; assert(A55LoadUpdate(&s,&p,t)==1053);
    p.idle=300; p.user=20000000; t+=500; assert(A55LoadUpdate(&s,&p,t)==1053 && !s.valid);
    A55LoadReset(&s);
    assert(!s.primed && !s.valid && s.target_mhz==1053);
    /* Every demand selected at any percent or limit is a published OPP and respects the cap. */
    for (unsigned limit=0;limit<=100;limit++) for (unsigned pct=0;pct<=100;pct++) {
        A55LoadReset(&s);
        p=initial(); p.max_percent=limit;
        A55LoadUpdate(&s,&p,t);
        assert(feed(&s,&p,&t,pct)==1053);
        uint32_t target=feed(&s,&p,&t,pct);
        assert(A55SupportedKhz(target*1000));
        assert(target==1053 || target<=1950*limit/100);
    }
    puts("PASS: bootstrap, load levels, hysteresis, active-plan cap, staleness, discontinuity, topology, 10,201 load/cap combinations");
    return 0;
}
