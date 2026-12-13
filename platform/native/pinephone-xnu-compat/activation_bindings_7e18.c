/* SPDX-License-Identifier: MIT */
/* Local, exact-build activation binding; generated Apple state stays private. */
#include <stddef.h>
#include <stdint.h>

#define CALL(type, address) ((type)(uintptr_t)(address))

static void (*const task_reference)(void *) =
    CALL(void (*)(void *), 0xc0027e25u);
static void (*const task_deallocate)(void *) =
    CALL(void (*)(void *), 0xc0028a11u);
static void *(*const task_map_reference)(void *) =
    CALL(void *(*)(void *), 0xc002eed3u);
static void (*const map_deallocate)(void *) =
    CALL(void (*)(void *), 0xc0043615u);
static int (*const task_suspend)(void *) =
    CALL(int (*)(void *), 0xc00288a7u);
static int (*const task_resume)(void *) =
    CALL(int (*)(void *), 0xc00287bbu);
static int (*const copyinmap)(void *, uint32_t, void *, size_t) =
    CALL(int (*)(void *, uint32_t, void *, size_t), 0xc003fb29u);
static int (*const write_user)(void *, const void *, uint32_t, size_t) =
    CALL(int (*)(void *, const void *, uint32_t, size_t), 0xc00436c7u);
static void (*const kprintf)(const char *, ...) =
    CALL(void (*)(const char *, ...), 0xc01a880du);
static void (*const panic)(const char *, ...) =
    CALL(void (*)(const char *, ...), 0xc001c13du);
static int (*const copyinstr)(uint32_t, void *, size_t, size_t *) =
    CALL(int (*)(uint32_t, void *, size_t, size_t *), 0xc00634b1u);
static int (*const exec_activate_image_call)(void *) =
    CALL(int (*)(void *), 0xc011d501u);
static void *(*const current_proc_external)(void) =
    CALL(void *(*)(void), 0xc0121dfdu);
static char *(*const proc_name_address)(void *) =
    CALL(char *(*)(void *), 0xc0121b4fu);
static int (*const sysctl_io_string)(void *, char *, size_t, int, int *) =
    CALL(int (*)(void *, char *, size_t, int, int *), 0xc012b751u);
static int (*const sysctl_hw_generic)(void *, void *, int, void *) =
    CALL(int (*)(void *, void *, int, void *), 0xc012c78du);

enum {
    SPRINGBOARD_STATE_GUARD = 0x00107338u,
    SPRINGBOARD_ACTIVATED = 0x00107340u,
};

#include "activation_state_7e18.h"

volatile uint32_t ahv_activation_exec_calls;
volatile uint32_t ahv_activation_image_calls;
volatile uint32_t ahv_activation_installed;
volatile uint32_t ahv_activation_inherited;
volatile uint32_t ahv_activation_rejected;
volatile uint32_t ahv_activation_failed;
volatile uint32_t ahv_activation_hw_machine_calls;
volatile uint32_t ahv_activation_hw_machine_scoped;
volatile uint32_t ahv_activation_hw_machine_passthrough;

static int same(const uint8_t *a, const uint8_t *b, size_t n)
{
    for (size_t i = 0; i < n; ++i) if (a[i] != b[i]) return 0;
    return 1;
}

static int name_is(const char *name, const char *expected)
{
    for (unsigned i = 0; i < 16; ++i) {
        if (name[i] != expected[i]) return 0;
        if (!expected[i]) return 1;
    }
    return expected[16] == 0;
}

static int path_is_springboard(const char *path)
{
    const char *base = path;
    for (unsigned i = 0; i < 128; ++i) {
        if (path[i] == '/') base = path + i + 1;
        if (!path[i]) break;
    }
    return name_is(base, "SpringBoard");
}

__attribute__((noreturn)) static void unsafe(uint32_t pid, uint32_t stage,
                                              int error)
{
    panic("AppleHV activation 7E18: unsafe pid=%u stage=%u error=%u",
          pid, stage, (uint32_t)error);
    for (;;) __asm__ volatile("wfi");
}

static void process_ready(void *process, uint32_t event, int syscall_result,
                          int forced, int already_exclusive)
{
    uint8_t *proc = process;
    if (!name_is((const char *)(proc + 0x14c), "SpringBoard")) return;
    if (forced != 0 && forced != 1) return;

    uint32_t pid = *(uint32_t *)(proc + 8);
    void *task = *(void **)(proc + 0xc);
    if (!task) return;
    task_reference(task);
    void *map = task_map_reference(task);
    if (!map) {
        task_deallocate(task);
        return;
    }

    uint8_t guard[sizeof(state_original)];
    uint32_t activated = 1, original = 0xffffffffu;
    uint32_t result = 4, stage = 0;
    int error = 0, suspended = 0;

    if (!already_exclusive) {
        stage = 1;
        error = task_suspend(task);
        if (error) goto done;
        suspended = 1;
    }

    stage = 2;
    error = copyinmap(map, SPRINGBOARD_STATE_GUARD, guard, sizeof(guard));
    if (error) goto done;
    if (same(guard, state_activated, sizeof(guard))) {
        result = 2;
        goto done;
    }
    if (!same(guard, state_original, sizeof(guard))) {
        result = 3;
        goto done;
    }

    stage = 3;
    error = write_user(map, &activated, SPRINGBOARD_ACTIVATED,
                       sizeof(activated));
    stage = 4;
    if (!error)
        error = copyinmap(map, SPRINGBOARD_STATE_GUARD, guard, sizeof(guard));
    if (!error && same(guard, state_activated, sizeof(guard))) {
        result = 1;
        goto done;
    }

    /* A failed target-map write may have been partial. Restore and verify the
     * exact original bytes before the child can run. */
    stage = 5;
    int rollback = write_user(map, &original, SPRINGBOARD_ACTIVATED,
                              sizeof(original));
    if (!rollback)
        rollback = copyinmap(map, SPRINGBOARD_STATE_GUARD, guard,
                             sizeof(guard));
    if (rollback || !same(guard, state_original, sizeof(guard)))
        unsafe(pid, stage, rollback ? rollback : error);
    result = 4;

done:
    if (suspended) {
        int resumed = task_resume(task);
        if (resumed) unsafe(pid, 6, resumed);
    }
    if (result == 1) ++ahv_activation_installed;
    else if (result == 2) ++ahv_activation_inherited;
    else if (result == 3) ++ahv_activation_rejected;
    else ++ahv_activation_failed;
    kprintf("AppleHV activation 7E18: pid=%u state=%u event=%u stage=%u error=%u syscall=%x\n",
            pid, result, event, stage, (uint32_t)error,
            (uint32_t)syscall_result);
    map_deallocate(map);
    task_deallocate(task);
}

int ahv_activation_exec_wrapper(void *process, void *arguments, void *retval)
{
    ++ahv_activation_exec_calls;
    char path[128];
    size_t copied = 0;
    int target = 0;
    uint32_t user_path = *(const uint32_t *)arguments;
    if (!copyinstr(user_path, path, sizeof(path), &copied) && copied)
        target = path_is_springboard(path);
    int result = CALL(int (*)(void *, void *, void *), 0xc011d98du)(
        process, arguments, retval);
    if ((result == 0 || result == -2) && target)
        process_ready(process, 1, result, 1, 0);
    return result;
}

int ahv_activation_image_wrapper(void *image)
{
    void *child;
    __asm__ volatile("mov %0, r8" : "=r"(child));
    ++ahv_activation_image_calls;
    int result = exec_activate_image_call(image);
    if (!result) process_ready(child, 3, result, 0, 1);
    return result;
}

int ahv_activation_hw_machine_wrapper(void *oid, void *arg1, int arg2,
                                      void *request)
{
    static char synthetic_machine[] = "iFPGA";
    ++ahv_activation_hw_machine_calls;
    if (oid == (void *)0xc022100cu && arg2 == 1) {
        void *process = current_proc_external();
        const char *name = process ? proc_name_address(process) : 0;
        if (name && name_is(name, "lockdownd")) {
            ++ahv_activation_hw_machine_scoped;
            int result = sysctl_io_string(request, synthetic_machine, 0, 0, 0);
            kprintf("AppleHV activation 7E18: scoped hw.machine pid=%u result=%u\n",
                    *(uint32_t *)((uint8_t *)process + 8), (uint32_t)result);
            return result;
        }
    }
    ++ahv_activation_hw_machine_passthrough;
    return sysctl_hw_generic(oid, arg1, arg2, request);
}
