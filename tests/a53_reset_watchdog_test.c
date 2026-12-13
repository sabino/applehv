/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "reset_watchdog.h"
int main(void)
{
    uint32_t registers[64],before[64];
    for(unsigned i=0;i<64;++i)registers[i]=0x92340000u+i*97u;
    memcpy(before,registers,sizeof(before));
    assert(ahv_a64_reset_watchdog_arm(0)==-1);
    assert(ahv_a64_reset_watchdog_arm((uintptr_t)registers+1)==-1);
    assert(ahv_a64_reset_watchdog_arm(UINTPTR_MAX-3)==-1);
    assert(!memcmp(before,registers,sizeof(before)));
    assert(!ahv_a64_reset_watchdog_arm((uintptr_t)registers));
    for(unsigned i=0;i<64;++i) {
        if(i==0xb0/4)assert(registers[i]==0x14af);
        else if(i==0xb4/4)assert(registers[i]==((before[i]&~3u)|1u));
        else if(i==0xb8/4)assert(registers[i]==((before[i]&~0xf1u)|0x21u));
        else assert(registers[i]==before[i]);
    }
    puts("FINAL_RESET_WATCHDOG_MASKS_PASS");return 0;
}
