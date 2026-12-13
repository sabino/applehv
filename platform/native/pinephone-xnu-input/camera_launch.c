/* SPDX-License-Identifier: MIT */
/* Exact-build numeric bindings and owned firmware guards are generated inputs.
 * The target is one generated exact process name after dyld maps its
 * shared cache. No on-disk executable or other process mapping is changed. */
#include "activation_patch.h"
#include "camera_launch_abi.h"
#include <stdint.h>
#include <stddef.h>

#ifdef AHV_CAMERA_LAUNCH_HOST_TEST
extern void (*ahv_camera_launch_test_symbol(const char *name))(void);
extern int ahv_camera_launch_test_sync(void *map, uint32_t address, size_t bytes);
extern void *ahv_camera_launch_test_kernel_map(void);
#define CALL(name, type) ((type)ahv_camera_launch_test_symbol(#name))
#define KERNEL_MAP() ahv_camera_launch_test_kernel_map()
#else
#define CALL(name, type) ((type)(uintptr_t)AHV_CAMERA_LAUNCH_##name)
#define KERNEL_MAP() (*(void **)(uintptr_t)AHV_CAMERA_LAUNCH_KERNEL_MAP)
#endif
typedef struct { void *task, *map; int suspended; uint32_t stage, error, pid; } Context;
typedef struct { uint32_t address, bytes; const uint8_t *expected; } AhvCameraGuard;
#include "camera_app_contract.h"
#ifndef AHV_CAMERA_LAUNCH_EXPECTED_NAME
#define AHV_CAMERA_LAUNCH_EXPECTED_NAME "MobileSlideShow"
#endif

static int same(const uint8_t *a, const uint8_t *b, size_t n)
{ for (size_t i = 0; i < n; ++i) if (a[i] != b[i]) return 0; return 1; }
static int outcome(Context *c, uint32_t stage, int error)
{ c->stage = stage; c->error = (uint32_t)error; return error; }
__attribute__((noreturn)) static void unsafe(uint32_t pid, const char *reason);
/* The outer transaction owns the suspension throughout guard checks, helper
 * allocation and the existing word/protection rollback transaction. */
static int suspend_cb(void *v) { return !((Context *)v)->suspended; }
static int resume_cb(void *v) { return !((Context *)v)->suspended; }
static int read_cb(void *v, uint32_t a, void *p, size_t n)
{ Context *c = v; int rc = CALL(COPYINMAP,
    int (*)(void *, uint32_t, void *, size_t))(c->map, a, p, n);
  if (rc) CALL(KPRINTF, void (*)(const char *, ...))(
      "AppleHV camera read: address=%08x bytes=%u error=%u\n", a, (uint32_t)n, (uint32_t)rc);
  return outcome(c, 3, rc); }
static int write_cb(void *v, uint32_t a, const void *p, size_t n)
{ Context *c = v; int rc = CALL(WRITE_USER,
    int (*)(void *, const void *, uint32_t, size_t))(c->map, p, a, n);
  if (rc) CALL(KPRINTF, void (*)(const char *, ...))(
      "AppleHV camera write: address=%08x bytes=%u error=%u\n", a, (uint32_t)n, (uint32_t)rc);
  return outcome(c, 4, rc); }
static int region_cb(void *v, uint32_t a, uint32_t *prot, uint32_t *max)
{
    Context *c = v;
    /* The shared-cache parent is R/max-RWX. Inspect the leaf and reject a
     * remaining submap; granting the parent's permissions would hide the
     * actual text protections. This exact kernel uses 32-bit addresses and
     * the 16-word SUBMAP_INFO_64 layout despite the API's _64 suffix. */
    uint32_t address = a, bytes = 0, info[16], count = 16, depth = 8;
    for (unsigned i = 0; i < 16; ++i) ((volatile uint32_t *)info)[i] = 0;
    int rc = CALL(VM_REGION_RECURSE,
        int (*)(void *, uint32_t *, uint32_t *, uint32_t *, uint32_t *, uint32_t *))(
            c->map, &address, &bytes, &depth, info, &count);
    CALL(KPRINTF, void (*)(const char *, ...))(
        "AppleHV camera region: query=%08x start=%08x bytes=%08x count=%u depth=%u submap=%u prot=%u max=%u error=%u\n",
        a, address, bytes, count, depth, info[12], info[0], info[1], (uint32_t)rc);
    if (!rc && (count != 16 || depth > 8 || info[12] || address > a || bytes < 4 ||
                address + bytes < address || address + bytes < a + 4)) rc = 1;
    if (!rc) { *prot = info[0]; *max = info[1]; }
    return outcome(c, 5, rc);
}
static int protect_page(Context *c, uint32_t a, uint32_t p, int maximum, int copy)
{
  int rc = CALL(VM_PROTECT,
    int (*)(void *, uint32_t, uint32_t, int, uint32_t))(
        c->map, a, 4096, maximum, p | (copy ? 16u : 0u));
  CALL(KPRINTF, void (*)(const char *, ...))(
      "AppleHV camera protect: address=%08x prot=%u maximum=%u copy=%u error=%u\n",
      a, p, (uint32_t)maximum, (uint32_t)copy, (uint32_t)rc);
  return outcome(c, 6, rc); }
static int overwrite_page(Context *c, uint32_t address, const void *snapshot)
{
    void *copy = 0, *kernel_map = KERNEL_MAP();
    if (!kernel_map) return 1;
    int rc = CALL(VM_MAP_COPYIN,
        int (*)(void *, uintptr_t, size_t, int, void **))(
            kernel_map, (uintptr_t)snapshot, 4096, 0, &copy);
    if (!rc && !copy) rc = 1;
    if (!rc) rc = CALL(VM_MAP_COPY_OVERWRITE,
        int (*)(void *, uint32_t, void *, int))(c->map, address, copy, 0);
    /* The overwrite consumes the copy only on success. */
    if (rc && copy) CALL(VM_MAP_COPY_DISCARD, void (*)(void *))(copy);
    return rc;
}
static int verify_page(Context *c, uint32_t address, const uint8_t *snapshot)
{
    uint8_t actual[64];
    for (unsigned i = 0; i < 4096; i += sizeof(actual)) {
        if (read_cb(c, address + i, actual, sizeof(actual)) ||
            !same(actual, snapshot + i, sizeof(actual))) return 1;
    }
    return 0;
}
static int protect_cb(void *v, uint32_t a, uint32_t p, int maximum, int copy)
{
    Context *c = v;
    if (!copy) return protect_page(c, a, p, maximum, 0);
    if (maximum || !(p & 2u) || a % 4096) return outcome(c, 6, 1);
    /* Copy a whole, aligned page through the VM-copy API before individual
     * word writes. Direct copyout cannot materialize this build's shared
     * submap reliably. Preserve and verify every unrelated byte. */
    uint8_t *snapshot = CALL(IOMALLOC_ALIGNED, void *(*)(size_t, size_t))(4096, 4096);
    if (!snapshot) return outcome(c, 6, 1);
    int rc = 1;
    if ((uintptr_t)snapshot % 4096 || read_cb(c, a, snapshot, 4096)) goto release;
    /* The task stays suspended until verified RX restoration. */
    rc = protect_page(c, a, p & ~4u, 0, 1);
    if (rc) goto release;
    rc = overwrite_page(c, a, snapshot);
    if (verify_page(c, a, snapshot)) {
        if (overwrite_page(c, a, snapshot) || verify_page(c, a, snapshot))
            unsafe(c->pid, "unverified whole-page rollback");
        if (!rc) rc = 1;
    }
release:
    CALL(IOFREE_ALIGNED, void (*)(void *, size_t))(snapshot, 4096);
    return outcome(c, 6, rc);
}
static int sync_cb(void *v, uint32_t a, size_t n)
{
    Context *c = v;
#ifdef AHV_CAMERA_LAUNCH_HOST_TEST
    return outcome(c, 7, ahv_camera_launch_test_sync(c->map, a, n));
#else
    void *old = CALL(MAP_SWITCH, void *(*)(void *))(c->map);
    for (uint32_t line = a & ~31u; line < a + n; line += 32u)
        __asm__ volatile("mcr p15,0,%0,c7,c10,1" :: "r"(line) : "memory");
    uint32_t zero = 0;
    __asm__ volatile("dsb sy\n mcr p15,0,%0,c7,c5,0\n dsb sy\n isb"
                     :: "r"(zero) : "memory");
    CALL(MAP_SWITCH, void *(*)(void *))(old);
    return outcome(c, 7, 0);
#endif
}
__attribute__((noreturn)) static void unsafe(uint32_t pid, const char *reason)
{
    CALL(PANIC, void (*)(const char *, ...))(
        "AppleHV camera launch: unsafe pid=%u reason=%s", pid, reason);
    for (;;) {
#ifndef AHV_CAMERA_LAUNCH_HOST_TEST
        __asm__ volatile("wfi");
#endif
    }
}
static int verify_helper(Context *c)
{
    uint8_t actual[64]; uint32_t prot = 0, max = 0;
    for (size_t i = 0; i < sizeof(camera_encode_code); i += sizeof(actual)) {
        size_t n = sizeof(camera_encode_code) - i;
        if (n > sizeof(actual)) n = sizeof(actual);
        if (read_cb(c, AHV_CAMERA_ENCODE_BASE + (uint32_t)i, actual, n) ||
            !same(actual, camera_encode_code + i, n)) return 1;
    }
    return region_cb(c, AHV_CAMERA_ENCODE_BASE, &prot, &max) || prot != 5 || max != 5;
}
static void install(Context *c, uint32_t pid, uint32_t event)
{
    uint32_t replaced = 0;
    for (unsigned i = 0; i < sizeof(camera_app_guards) / sizeof(camera_app_guards[0]); ++i) {
        const AhvCameraGuard *g = &camera_app_guards[i];
        uint8_t actual[128], expected[128];
        if (g->bytes > sizeof(actual) || read_cb(c, g->address, actual, g->bytes)) {
            CALL(KPRINTF, void (*)(const char *, ...))(
                "AppleHV camera launch: pending pid=%u event=%u guard=%u error=%u\n",
                pid, event, i, c->error); return;
        }
        for (uint32_t j = 0; j < g->bytes; ++j) expected[j] = g->expected[j];
        for (unsigned j = 0; j < sizeof(camera_app_words) / sizeof(camera_app_words[0]); ++j) {
            const AhvActivationPatchWord *p = &camera_app_words[j];
            if (p->address < g->address || p->address + 4 > g->address + g->bytes) continue;
            uint32_t at = p->address - g->address, value = 0;
            for (unsigned k = 0; k < 4; ++k) value |= (uint32_t)actual[at + k] << (k * 8);
            if (value == p->replacement) {
                ++replaced;
                for (unsigned k = 0; k < 4; ++k) expected[at + k] = (uint8_t)(value >> (k * 8));
            }
        }
        if (!same(actual, expected, g->bytes)) {
            CALL(KPRINTF, void (*)(const char *, ...))(
                "AppleHV camera launch: rejected pid=%u guard=%u address=%08x\n",
                pid, i, g->address); return;
        }
    }
    const uint32_t count = sizeof(camera_app_words) / sizeof(camera_app_words[0]);
    if (replaced && replaced != count) unsafe(pid, "mixed camera redirects");
    if (replaced == count) {
        if (verify_helper(c)) unsafe(pid, "inherited helper mismatch");
        return;
    }
    uint32_t address = AHV_CAMERA_ENCODE_BASE;
    int error = CALL(VM_ALLOCATE, int (*)(void *, uint32_t *, uint32_t, int))(
        c->map, &address, 4096, 0);
    if (error) {
        CALL(KPRINTF, void (*)(const char *, ...))(
            "AppleHV camera launch: allocation refused pid=%u error=%u\n", pid, (uint32_t)error);
        return;
    }
    if (address != AHV_CAMERA_ENCODE_BASE) unsafe(pid, "fixed allocation moved");
    if (write_cb(c, address, camera_encode_code, sizeof(camera_encode_code)) ||
        protect_cb(c, address, 5, 0, 0) || protect_cb(c, address, 5, 1, 0) ||
        verify_helper(c) || sync_cb(c, address, sizeof(camera_encode_code))) goto fail;
    AhvActivationPatchVM vm = {c, suspend_cb, resume_cb, read_cb, write_cb,
                               region_cb, protect_cb, sync_cb};
    AhvActivationPatchSpec spec = {camera_app_words, count, 0};
    AhvActivationPatchReceipt result = ahv_activation_patch_install(&vm, &spec);
    CALL(KPRINTF, void (*)(const char *, ...))(
        "AppleHV camera launch: pid=%u event=%u result=%u words=%u helper_bytes=%u stage=%u error=%u still=640x480 queue=6 ImageIO=1\n",
        pid, event, result.result, (uint32_t)result.patched_words,
        (uint32_t)sizeof(camera_encode_code), c->stage, c->error);
    if (result.result == AHV_ACTIVATION_PATCH_UNSAFE) unsafe(pid, "unverified word rollback");
    if (result.result == AHV_ACTIVATION_PATCH_INSTALLED ||
        result.result == AHV_ACTIVATION_PATCH_ALREADY) return;
fail:
    if (CALL(VM_DEALLOCATE, int (*)(void *, uint32_t, uint32_t))(c->map, address, 4096))
        unsafe(pid, "failed helper cleanup");
}
static void process_ready(void *process, uint32_t event)
{
    if (!process) return;
    const char *name = (const char *)process + AHV_CAMERA_LAUNCH_PROCESS_NAME;
    static const char expected[] = AHV_CAMERA_LAUNCH_EXPECTED_NAME;
    for (unsigned i = 0; i < sizeof(expected); ++i) if (name[i] != expected[i]) return;
    uint32_t pid = *(uint32_t *)((uintptr_t)process + AHV_CAMERA_LAUNCH_PID);
    void *task = *(void **)((uintptr_t)process + AHV_CAMERA_LAUNCH_TASK);
    if (!task) return;
    CALL(TASK_REFERENCE, void (*)(void *))(task);
    void *map = CALL(TASK_MAP_REFERENCE, void *(*)(void *))(task);
    if (map) {
        Context c = {task, map, 0, 0, 0, pid};
        if (!CALL(TASK_SUSPEND, int (*)(void *))(task)) {
            c.suspended = 1;
            install(&c, pid, event);
            if (CALL(TASK_RESUME, int (*)(void *))(task)) unsafe(pid, "task resume failed");
        }
        CALL(MAP_DEALLOCATE, void (*)(void *))(map);
    }
    CALL(TASK_DEALLOCATE, void (*)(void *))(task);
}
int ahv_camera_shared_map(void *process, void *arguments, void *retval)
{
    int result = CALL(SHARED_MAP, int (*)(void *, void *, void *))(process, arguments, retval);
    if (!result) process_ready(process, 1);
    return result;
}
int ahv_camera_shared_check(void *process, void *arguments, void *retval)
{
    int result = CALL(SHARED_CHECK, int (*)(void *, void *, void *))(process, arguments, retval);
    if (!result) process_ready(process, 2);
    return result;
}
