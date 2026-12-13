/* SPDX-License-Identifier: MIT */
#include "unattended_watchdog.h"
int ahv_unattended_watchdog_allows(AhvUnattendedWatchdog *s,uint64_t now,
                                  uint32_t frequency,uint32_t seconds)
{
    if(!s || s->expired)return 0;
    if(frequency!=24000000u || !seconds || seconds>3600u) {
        s->expired=1;return 0;
    }
    if(!s->started) {s->started=1;s->start=now;}
    if(now-s->start>=(uint64_t)24000000u*seconds) {s->expired=1;return 0;}
    return 1;
}
#ifdef AHV_UNATTENDED_SECONDS
static AhvUnattendedWatchdog state;
int ahv_trial_deadline_allow(void)
{
    uint32_t lo,hi,frequency;
    __asm__ volatile("mrc p15,0,%0,c14,c0,0":"=r"(frequency));
    __asm__ volatile("mrrc p15,0,%0,%1,c14":"=r"(lo),"=r"(hi));
    return ahv_unattended_watchdog_allows(&state,((uint64_t)hi<<32)|lo,
                                         frequency,AHV_UNATTENDED_SECONDS);
}
#endif
