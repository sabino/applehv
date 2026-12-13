/* SPDX-License-Identifier: MIT
 * Ordering ledger for writes accepted by the asynchronous storage nub.
 * All state transitions except ahv_storage_order_sync hold the nub's lock.
 */
#ifndef APPLEHV_PINEPHONE_XNU_STORAGE_ORDER_H
#define APPLEHV_PINEPHONE_XNU_STORAGE_ORDER_H

#include <stdint.h>

typedef struct {
    uint64_t accepted_writes;
    uint64_t finished_writes;
    void *worker_thread;
    unsigned write_failed;
} AhvStorageOrder;

typedef struct {
    void *context;
    void (*lock)(void *context);
    void (*unlock)(void *context);
    void *(*current_thread)(void *context);
    void (*sleep_ms)(void *context, uint32_t milliseconds);
} AhvStorageOrderOps;

typedef enum {
    AHV_STORAGE_SYNC_OK = 0,
    AHV_STORAGE_SYNC_FAILED,
    AHV_STORAGE_SYNC_REENTRANT,
    AHV_STORAGE_SYNC_TIMEOUT,
    AHV_STORAGE_SYNC_BAD_ARGUMENT
} AhvStorageSyncResult;

void ahv_storage_order_accept_write(AhvStorageOrder *order);
void ahv_storage_order_finish_write(AhvStorageOrder *order, int success);
/* Snapshots the accepted writes under lock and waits for their physical
 * transfers to finish. Completion callbacks may reenter after accounting.
 * Later admissions are outside this barrier. A failed write remains visible
 * to every later sync. */
AhvStorageSyncResult ahv_storage_order_sync(AhvStorageOrder *order,
                                             const AhvStorageOrderOps *ops,
                                             uint32_t timeout_ms,
                                             uint32_t *waited_ms);

#endif
