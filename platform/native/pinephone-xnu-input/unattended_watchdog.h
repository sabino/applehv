/* SPDX-License-Identifier: MIT */
#ifndef AHV_UNATTENDED_WATCHDOG_H
#define AHV_UNATTENDED_WATCHDOG_H
#include <stdint.h>
typedef struct { uint64_t start; uint32_t started,expired; } AhvUnattendedWatchdog;
int ahv_unattended_watchdog_allows(AhvUnattendedWatchdog *,uint64_t,uint32_t,uint32_t);
int ahv_trial_deadline_allow(void);
#endif
