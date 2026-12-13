/* SPDX-License-Identifier: MIT */
#include "order.h"

void ahv_storage_order_accept_write(AhvStorageOrder *order)
{
    order->accepted_writes++;
}

void ahv_storage_order_finish_write(AhvStorageOrder *order, int success)
{
    if (!success) order->write_failed = 1;
    order->finished_writes++;
}

AhvStorageSyncResult ahv_storage_order_sync(AhvStorageOrder *order,
                                             const AhvStorageOrderOps *ops,
                                             uint32_t timeout_ms,
                                             uint32_t *waited_ms)
{
    if (!order || !ops || !ops->lock || !ops->unlock ||
        !ops->current_thread || !ops->sleep_ms || !timeout_ms)
        return AHV_STORAGE_SYNC_BAD_ARGUMENT;
    void *caller = ops->current_thread(ops->context);
    if (!caller) return AHV_STORAGE_SYNC_BAD_ARGUMENT;
    ops->lock(ops->context);
    uint64_t target = order->accepted_writes;
    ops->unlock(ops->context);
    for (uint32_t elapsed = 0;; elapsed++) {
        ops->lock(ops->context);
        uint64_t finished = order->finished_writes;
        unsigned failed = order->write_failed;
        void *worker = order->worker_thread;
        ops->unlock(ops->context);
        if (finished >= target) {
            if (waited_ms) *waited_ms = elapsed;
            return failed ? AHV_STORAGE_SYNC_FAILED : AHV_STORAGE_SYNC_OK;
        }
        if (worker == caller) {
            if (waited_ms) *waited_ms = elapsed;
            return AHV_STORAGE_SYNC_REENTRANT;
        }
        if (elapsed == timeout_ms) {
            if (waited_ms) *waited_ms = elapsed;
            return AHV_STORAGE_SYNC_TIMEOUT;
        }
        ops->sleep_ms(ops->context, 1);
    }
}
