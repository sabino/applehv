/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_A53_LIFECYCLE_H
#define APPLEHV_A53_LIFECYCLE_H

#include <stdint.h>

#define AHV_A53_LIFECYCLE_VERSION 1u
#define AHV_A53_NATIVE_TTBCR 2u
#define AHV_A53_EL2_RECEIPT_MAGIC 0x41353345u

/* These are integration attestations, not capabilities inferred by this
 * library. The private binder/EL2 handoff must establish each one. */
#define AHV_A53_OTHER_CPUS_QUIESCENT (1u << 0)
#define AHV_A53_PAYLOAD_CLEAN_TO_POC (1u << 1)
#define AHV_A53_LOW_RESET_GUARDED (1u << 2)
#define AHV_A53_DEEP_SLEEP_GUARDED (1u << 3)
#define AHV_A53_DEVICE_MAPPINGS_REVIEWED (1u << 4)
#define AHV_A53_RESET_REQUIRES_DRAIN (1u << 5)
#define AHV_A53_LEGACY_PORT_ABSENT (1u << 6)
#define AHV_A53_REQUIRED_ATTESTATIONS 0x7fu

typedef enum
{
  AHV_A53_OK = 0,
  AHV_A53_BAD_ARGUMENT = -1,
  AHV_A53_BAD_POLICY = -2,
  AHV_A53_UNSUPPORTED_CPU = -3,
  AHV_A53_BAD_ENTRY_STATE = -4,
  AHV_A53_BAD_EL2_STATE = -5,
  AHV_A53_NOT_READY = -6,
  AHV_A53_DRAIN_FAILED = -7,
  AHV_A53_RESET_RETURNED = -8,
  AHV_A53_BAD_RUNTIME_STATE = -9
} AhvA53Status;

typedef struct
{
  uint32_t version;
  uint32_t online_cpus;
  uint32_t boot_affinity;       /* MPIDR Aff2:Aff0, without MP/U flags. */
  uint32_t attestations;
} AhvA53Policy;

/* The first eight words are filled by ahv_a53_read_entry_sample(). The EL2
 * values must come from the resident handoff's actual readback; EL1 cannot
 * read them. EL3 must independently permit the same CP15/FP/timer accesses. */
typedef struct
{
  uint32_t midr;
  uint32_t mpidr;
  uint32_t cpsr;
  uint32_t sctlr;
  uint32_t ctr;
  uint32_t clidr;
  uint32_t ttbcr;
  uint32_t scratch_sp;
  uint32_t hcr_el2;
  uint32_t cptr_el2;
  uint32_t hstr_el2;
  uint32_t el2_receipt_magic;
} AhvA53EntrySample;

typedef struct
{
  uint32_t midr;
  uint32_t mpidr;
  uint32_t sctlr;
  uint32_t ttbcr;
} AhvA53RuntimeSample;

typedef struct
{
  uint32_t ready;
  AhvA53Status last_status;
  AhvA53Policy policy;
  AhvA53EntrySample entry;
  uint32_t legacy_port_queries;
  uint32_t reset_attempts;
  uint32_t drain_failures;
  uint32_t reset_returns;
} AhvA53Lifecycle;

typedef int (*AhvA53Drain)(void *context);
typedef void (*AhvA53RequestReset)(void *context, uintptr_t watchdog_va);
typedef struct
{
  void *context;
  AhvA53Drain drain;           /* Zero only after accepted storage is drained. */
  AhvA53RequestReset request;  /* Production backend must not return. */
  uintptr_t watchdog_va;      /* Reviewed Device VA, or zero for no fallback. */
} AhvA53ResetBackend;

/* All APIs are single-CPU calls with no concurrent lifecycle mutation.
 * Failed initialization invalidates a previously ready state. No Apple or
 * hardware state is modified by these C policy/receipt functions. */
AhvA53Status ahv_a53_lifecycle_init(AhvA53Lifecycle *state,
                                   const AhvA53Policy *policy,
                                   const AhvA53EntrySample *sample);
AhvA53Status ahv_a53_legacy_port_state(AhvA53Lifecycle *state, uint32_t *value);
/* Read-only eligibility gate for a native adapter. The caller must capture
 * the live EL1 sample while protecting its operation from regime changes.
 * EL2 policy comes from the validated, immutable handoff receipt: the
 * resident monitor must not subsequently change it. This gate does not
 * mask interrupts, pin pages, inspect PAR, or establish access atomicity. */
AhvA53Status ahv_a53_runtime_eligible(const AhvA53Lifecycle *state,
                                     const AhvA53RuntimeSample *sample);
AhvA53Status ahv_a53_request_drained_reset(AhvA53Lifecycle *state,
                                          const AhvA53ResetBackend *backend);

/* Privileged original A32 entries, linked separately from the host policy.
 * cold_prepare requires SVC ARM, A/I/F masked, M/C/I disabled and one CPU.
 * It does not clean D-cache or prove the integration attestations. It makes
 * the little-endian legacy short-descriptor policy explicit and returns
 * 0/-1. r0-r3/r12/APSR may change; r4-r11/SP/LR are preserved.
 *
 * read_entry_sample touches only the first eight words of a valid writable
 * sample; r0-r3 are caller-clobbered. Both entries require EL2 CP15 access.
 */
int ahv_a53_cold_prepare(void);
void ahv_a53_read_entry_sample(AhvA53EntrySample *sample);
void ahv_a53_read_runtime_sample(AhvA53RuntimeSample *sample);

/* AArch64 EL2-only entry, built from el2_receipt.S, never called as A32.
 * Store actual HCR/CPTR/HSTR into sample+32/+36/+40, then the ready marker
 * at +44. sample must be a valid 64-byte-aligned Normal RAM reservation.
 * Cleans the receipt's cache line to PoC and completes DSB/ISB. Returns
 * 0/-1; AAPCS64 x0-x3/flags may change, other registers/SP are preserved.
 * Call after final EL2 policy configuration, before the one-way A32 ERET. */
int ahv_a53_capture_el2_receipt(AhvA53EntrySample *sample);

/* WFI preserves all registers, flags and masks. The native interrupt and
 * decrementer policy belongs to the caller; HCR.TWI must be clear. */
void ahv_a53_wfi_idle(void);

/* Position independent, no stack/data access, no return and no reset. Safe
 * to copy into the reviewed physical low vector. A private integration may
 * identify the guard by PC; no virtual diagnostic pointer is assumed. */
_Noreturn void ahv_a53_reject_legacy_resume(void);
_Noreturn void ahv_a53_reject_deep_sleep(void);

/* Called only after a successful drain. This A64-board backend arms the
 * supplied Device-mapped WDOG0 for two seconds immediately before requesting
 * the resident EL2 AHVR reset service. Zero explicitly omits that net. An
 * unexpected HVC return parks with the net already armed. Never called by the
 * unsupported-resume guards. Valid stack and reviewed EL2 service required. */
_Noreturn void ahv_a53_hvc_system_reset(uintptr_t watchdog_va);

#endif
