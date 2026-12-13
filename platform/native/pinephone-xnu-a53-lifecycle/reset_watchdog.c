/* SPDX-License-Identifier: MIT */
/* Original A64 WDOG0 final-reset operation. Numeric provenance: pinned
 * primary sunxi watchdog/A64 DT definitions linked in chapter 113. */
#include "reset_watchdog.h"
int ahv_a64_reset_watchdog_arm(uintptr_t timer_va)
{
    if(!timer_va || (timer_va&3u) || timer_va>UINTPTR_MAX-0xbbu)return -1;
    volatile uint32_t *w=(volatile uint32_t *)timer_va;
    w[0xb4/4]=(w[0xb4/4]&~3u)|1u;       /* System reset, preserve other bits. */
    w[0xb8/4]=(w[0xb8/4]&~0xf1u)|0x21u;/* Two seconds, enabled. */
    w[0xb0/4]=0x14afu;                  /* Mandatory restart key and reload. */
#ifndef AHV_RESET_WATCHDOG_HOST_TEST
    __asm__ volatile("dsb sy" ::: "memory");
#endif
    return (w[0xb4/4]&3u)==1u && (w[0xb8/4]&0xf1u)==0x21u?0:-1;
}
