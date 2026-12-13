/* SPDX-License-Identifier: MIT; original QEMU-only fixture layout. */
#define PROBE_SAMPLE 0x40500000
#define PROBE_MAIL 0x40500100
#define PROBE_TABLE_A 0x40400000
#define PROBE_TABLE_B 0x40404000
#define PROBE_GUARD_COPY 0x40300000
#define PROBE_WDOG_SINK 0x40501000

#ifndef __ASSEMBLER__
#include <stdint.h>
typedef struct {
  volatile uint32_t mode;
  volatile uint32_t count;
  volatile uint32_t operand_xor;
  volatile uint32_t operand_sum;
  volatile uint32_t clean_count;
  volatile uint32_t invalidate_count;
  volatile uint32_t wfi_count;
  volatile uint32_t guard_count;
  volatile uint32_t reset_count;
  volatile uint32_t continuation;
  volatile uint32_t guard_pc;
  volatile uint32_t reset_seen_magic;
  volatile uint32_t watchdog_argument;
} ProbeMail;
#endif
