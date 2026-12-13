/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_XNU_STORAGE_COMPLETE_H
#define APPLEHV_PINEPHONE_XNU_STORAGE_COMPLETE_H

#include <stdint.h>

/*
 * Bridge the AArch32 EABI six-word call to the measured 4A102 legacy action
 * convention. `action` is an untyped raw code pointer; NULL is a no-op.
 */
void ahv_legacy_storage_complete(void *target, void *action, void *parameter,
                                 int32_t status, uint32_t actual_lo,
                                 uint32_t actual_hi);

#endif
