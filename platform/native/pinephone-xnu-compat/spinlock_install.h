/* SPDX-License-Identifier: MIT */
#ifndef AHV_SPINLOCK_INSTALL_H
#define AHV_SPINLOCK_INSTALL_H
#include <stddef.h>
#include <stdint.h>

#define AHV_SPINLOCK_PAGE 4096u
#define AHV_SPINLOCK_CODE_BYTES 44u
#define AHV_SPINLOCK_GUARD_MAX 64u
/* Callbacks run on a kernel thread, never an exception/IRQ path. They return
 * zero on success, perform normal VM fault/COW processing and never write
 * outside the addressed task. allocate_near must not overwrite a mapping.
 * suspend must stop all task threads until its matching resume.
 */
typedef struct {
    void *context;
    int (*suspend)(void *);
    int (*resume)(void *);
    int (*read)(void *, uint32_t, void *, size_t);
    int (*write)(void *, uint32_t, const void *, size_t);
    int (*region)(void *, uint32_t, uint32_t *, uint32_t *);
    int (*allocate_near)(void *, uint32_t, uint32_t *);
    int (*deallocate)(void *, uint32_t);
    /* copy=1 establishes private COW; maximum=1 restores maximum rights. */
    int (*protect)(void *, uint32_t, uint32_t, int maximum, int copy);
    int (*sync_code)(void *, uint32_t, size_t);
} AhvSpinlockVM;

typedef struct {
    uint32_t entry, slow;
    const uint8_t *expected;
    size_t expected_bytes;
    const uint8_t *code; /* exactly 44 bytes; final literal is replaced */
    /* Some legacy VM submaps report R/R while their contained code executes.
     * Opt in only after the integrator verifies that executable mapping.
     * Temporary writing then uses RW; both original R rights are restored. */
    int executable_read_submap;
} AhvSpinlockSpec;

typedef enum {
    AHV_SPINLOCK_INVALID = 0,
    AHV_SPINLOCK_INSTALLED,
    AHV_SPINLOCK_ALREADY,
    AHV_SPINLOCK_REJECTED,
    AHV_SPINLOCK_FAILED,
    /* Do not resume or release the task on an unverified rollback. */
    AHV_SPINLOCK_UNSAFE
} AhvSpinlockResult;

typedef struct {
    AhvSpinlockResult result;
    uint32_t helper;
    int suspended;
} AhvSpinlockReceipt;

/* Only the aligned entry word changes. Threads stopped at later instructions
 * can finish the original function. All failed writes restore and read-check
 * that word, synchronize code and restore both current and maximum rights.
 */
AhvSpinlockReceipt ahv_spinlock_install(const AhvSpinlockVM *,
                                      const AhvSpinlockSpec *);
#endif
