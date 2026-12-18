/* SPDX-License-Identifier: MIT */
#pragma once
/* A level that stays low with real packets is productive. Two deliveries at
 * persistent LOW with no queued data constitute a stuck assertion. Each
 * delivery consumes at most one Y771 READ_ONE + a single bounded READ_ALL. */
static inline int N976nStuckAssertion(unsigned *streak,int low,int progress)
{
    if(!low || progress){*streak=0;return 0;}
    if(*streak<2)++*streak;
    return *streak>=2;
}

/* Snapshot values and the two owners' gates are read under one provider
 * lock. A hardware mask inconsistent with either owner's state is terminal. */
static inline int N976nPinMaskMatches(unsigned armed,unsigned enabled,
                                      unsigned paused,unsigned fault,unsigned mask)
{
    if(armed>1 || enabled>1 || paused>1 || fault || mask==~0U)return 0;
    return (mask&1U)==(unsigned)!(armed && enabled && !paused);
}
