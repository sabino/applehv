#ifndef AHV_SPINLOCK_LAUNCH_H
#define AHV_SPINLOCK_LAUNCH_H

enum AhvSpinlockLaunchEvent {
    AHV_SPINLOCK_EXEC_RETURN = 1,
    AHV_SPINLOCK_SHARED_MAP_RETURN = 2
};

typedef struct {
    void *context;
    int (*original)(void *context, void *process, void *arguments, void *retval);
    void (*ready)(void *context, void *process,
                  enum AhvSpinlockLaunchEvent event, int original_result);
    int exec_just_return;
} AhvSpinlockLaunchBindings;

/* Run the stock operation once, then inspect the caller's newly mapped text
 * before returning to user space. Mapping readiness requires exact code and VM
 * checks even when the stock operation reports an already-existing mapping.
 * The ready callback owns references/quiescence and the guarded COW install;
 * it must not change the original result or retval. No periodic PID scan. */
int ahv_spinlock_launch_call(const AhvSpinlockLaunchBindings *bindings,
                            enum AhvSpinlockLaunchEvent event, int enabled,
                            void *process, void *arguments, void *retval);
#endif
