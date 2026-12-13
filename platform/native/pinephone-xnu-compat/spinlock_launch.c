#include "spinlock_launch.h"

int ahv_spinlock_launch_call(const AhvSpinlockLaunchBindings *b,
                            enum AhvSpinlockLaunchEvent event, int enabled,
                            void *process, void *arguments, void *retval)
{
    if (!b || !b->original) return -1;
    int result = b->original(b->context, process, arguments, retval);
    if (enabled && b->ready &&
        (event == AHV_SPINLOCK_SHARED_MAP_RETURN ||
         (event == AHV_SPINLOCK_EXEC_RETURN &&
          (result == 0 || result == b->exec_just_return))))
        b->ready(b->context, process, event, result);
    return result;
}
