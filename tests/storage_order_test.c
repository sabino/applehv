/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "order.h"

typedef struct {
    AhvStorageOrder order;
    unsigned locked;
    unsigned sleeps;
    unsigned finish_at;
    unsigned fail_completion;
    unsigned admit_later;
    void *caller;
} Fake;

static void lock(void *context)
{
    Fake *fake = context;
    assert(!fake->locked);
    fake->locked = 1;
}

static void unlock(void *context)
{
    Fake *fake = context;
    assert(fake->locked);
    fake->locked = 0;
}

static void *current_thread(void *context)
{
    return ((Fake *)context)->caller;
}

static void sleep_ms(void *context, uint32_t milliseconds)
{
    Fake *fake = context;
    assert(!fake->locked && milliseconds == 1);
    fake->sleeps++;
    if (fake->admit_later && fake->sleeps == 1) {
        lock(fake);
        ahv_storage_order_accept_write(&fake->order);
        unlock(fake);
    }
    if (fake->sleeps == fake->finish_at) {
        lock(fake);
        ahv_storage_order_finish_write(&fake->order,
                                        !fake->fail_completion);
        unlock(fake);
    }
}

static AhvStorageOrderOps ops(Fake *fake)
{
    return (AhvStorageOrderOps){fake, lock, unlock, current_thread,
                                 sleep_ms};
}

static void test_delayed_completion_and_snapshot(void)
{
    Fake fake = {.caller = (void *)(uintptr_t)1,
                 .finish_at = 3, .admit_later = 1};
    fake.order.worker_thread = (void *)(uintptr_t)2;
    ahv_storage_order_accept_write(&fake.order);
    AhvStorageOrderOps callbacks = ops(&fake);
    uint32_t waited = 99;
    assert(ahv_storage_order_sync(&fake.order, &callbacks, 10, &waited) ==
           AHV_STORAGE_SYNC_OK);
    assert(waited == 3 && fake.sleeps == 3 && !fake.locked);
    assert(fake.order.accepted_writes == 2 && fake.order.finished_writes == 1);
}

static void test_failure_propagates_and_sticks(void)
{
    Fake fake = {.caller = (void *)(uintptr_t)1,
                 .finish_at = 2, .fail_completion = 1};
    fake.order.worker_thread = (void *)(uintptr_t)2;
    ahv_storage_order_accept_write(&fake.order);
    AhvStorageOrderOps callbacks = ops(&fake);
    uint32_t waited = 99;
    assert(ahv_storage_order_sync(&fake.order, &callbacks, 10, &waited) ==
           AHV_STORAGE_SYNC_FAILED);
    assert(waited == 2 && !fake.locked);
    assert(ahv_storage_order_sync(&fake.order, &callbacks, 10, &waited) ==
           AHV_STORAGE_SYNC_FAILED);
    assert(waited == 0 && fake.sleeps == 2);
}

static void test_completion_callback_does_not_deadlock(void)
{
    Fake fake = {.caller = (void *)(uintptr_t)1};
    fake.order.worker_thread = fake.caller;
    ahv_storage_order_accept_write(&fake.order);
    AhvStorageOrderOps callbacks = ops(&fake);
    uint32_t waited = 99;
    assert(ahv_storage_order_sync(&fake.order, &callbacks, 10, &waited) ==
           AHV_STORAGE_SYNC_REENTRANT);
    assert(waited == 0 && fake.sleeps == 0 && !fake.locked);
    ahv_storage_order_finish_write(&fake.order, 1);
    assert(ahv_storage_order_sync(&fake.order, &callbacks, 10, &waited) ==
           AHV_STORAGE_SYNC_OK);
    assert(waited == 0 && fake.sleeps == 0);
}

static void test_timeout_is_bounded(void)
{
    Fake fake = {.caller = (void *)(uintptr_t)1};
    fake.order.worker_thread = (void *)(uintptr_t)2;
    ahv_storage_order_accept_write(&fake.order);
    AhvStorageOrderOps callbacks = ops(&fake);
    uint32_t waited = 99;
    assert(ahv_storage_order_sync(&fake.order, &callbacks, 3, &waited) ==
           AHV_STORAGE_SYNC_TIMEOUT);
    assert(waited == 3 && fake.sleeps == 3 && !fake.locked);
}

int main(void)
{
    test_delayed_completion_and_snapshot();
    test_failure_propagates_and_sticks();
    test_completion_callback_does_not_deadlock();
    test_timeout_is_bounded();
    puts("storage_order_test: PASS");
    return 0;
}
