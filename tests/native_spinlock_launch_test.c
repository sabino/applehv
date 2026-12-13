#include <assert.h>
#include <stdio.h>
#include "../platform/native/pinephone-xnu-compat/spinlock_launch.h"

static int stock_result, calls, ready_calls, argument, process, retval;
static enum AhvSpinlockLaunchEvent expected_event;
static int original(void *ctx, void *p, void *args, void *ret)
{
    assert(ctx == &calls && p == &process && args == &argument && ret == &retval);
    assert(calls == 0 && ready_calls == 0);
    ++calls;
    *(int *)ret = 123;
    return stock_result;
}
static void ready(void *ctx, void *p, enum AhvSpinlockLaunchEvent event, int result)
{
    assert(ctx == &calls && p == &process && event == expected_event);
    assert(calls == 1 && retval == 123 && result == stock_result);
    ++ready_calls;
}
static void check(const AhvSpinlockLaunchBindings *b,
                  enum AhvSpinlockLaunchEvent event, int enabled,
                  int result, int expect_ready)
{
    calls = ready_calls = retval = 0;
    expected_event = event; stock_result = result;
    assert(ahv_spinlock_launch_call(b,event,enabled,&process,&argument,&retval) == result);
    assert(calls == 1 && ready_calls == expect_ready && retval == 123);
}
int main(void)
{
    AhvSpinlockLaunchBindings b = {&calls,original,ready,-2};
    check(&b,AHV_SPINLOCK_EXEC_RETURN,1,0,1);
    check(&b,AHV_SPINLOCK_EXEC_RETURN,1,-2,1);
    check(&b,AHV_SPINLOCK_EXEC_RETURN,1,13,0);
    check(&b,AHV_SPINLOCK_EXEC_RETURN,0,0,0);
    check(&b,AHV_SPINLOCK_SHARED_MAP_RETURN,1,0,1);
    check(&b,AHV_SPINLOCK_SHARED_MAP_RETURN,1,17,1);
    check(&b,AHV_SPINLOCK_SHARED_MAP_RETURN,0,17,0);
    check(&b,(enum AhvSpinlockLaunchEvent)99,1,0,0);
    b.ready = 0;
    check(&b,AHV_SPINLOCK_EXEC_RETURN,1,0,0);
    assert(ahv_spinlock_launch_call(0,AHV_SPINLOCK_EXEC_RETURN,1,0,0,0) == -1);
    b.original = 0;
    assert(ahv_spinlock_launch_call(&b,AHV_SPINLOCK_EXEC_RETURN,1,0,0,0) == -1);
    puts("native_spinlock_launch_test: PASS");
    return 0;
}
