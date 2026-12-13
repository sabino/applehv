/* SPDX-License-Identifier: MIT */
#include "spinlock_install.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { ENTRY = 0x30001000u, HELPER = 0x31000000u, SLOW = ENTRY + 16 };
typedef struct {
    uint8_t text[52], original[52], helper[44];
    unsigned calls, fail, permanent_write_failure;
    int suspended, allocated;
    uint32_t prot, maximum, hprot, hmaximum;
    uint32_t entry;
} Fake;
static int fault(Fake *f) { return ++f->calls == f->fail; }
static int suspend_task(void *c) {
    Fake *f = c; if (fault(f)) return 1;
    assert(!f->suspended); f->suspended = 1; return 0;
}
static int resume_task(void *c) {
    Fake *f = c; assert(f->suspended); if (fault(f)) return 1;
    f->suspended = 0; return 0;
}
static int read_mem(void *c, uint32_t a, void *p, size_t n) {
    Fake *f = c; assert(f->suspended); if (fault(f)) return 1;
    if (a == f->entry && n <= sizeof(f->text)) memcpy(p, f->text, n);
    else if (a == HELPER && f->allocated && n <= sizeof(f->helper)) memcpy(p, f->helper, n);
    else return 1;
    return 0;
}
static int write_mem(void *c, uint32_t a, const void *p, size_t n) {
    Fake *f = c; assert(f->suspended);
    int failed = fault(f) || (a == f->entry && f->permanent_write_failure);
    uint8_t *out;
    if (a == f->entry && n <= sizeof(f->text)) { assert(f->prot & 2); out = f->text; }
    else { assert(a == HELPER && f->allocated && n <= sizeof(f->helper)); assert(f->hprot & 2); out = f->helper; }
    /* A partial copyout must also be rolled back. */
    memcpy(out, p, failed ? 2 : n);
    return failed;
}
static int region(void *c, uint32_t a, uint32_t *p, uint32_t *m) {
    Fake *f = c; if (fault(f)) return 1;
    if (a == f->entry) { *p = f->prot; *m = f->maximum; }
    else if (a == HELPER && f->allocated) { *p = f->hprot; *m = f->hmaximum; }
    else return 1;
    return 0;
}
static int allocate(void *c, uint32_t near, uint32_t *a) {
    Fake *f = c; assert(f->suspended && near == f->entry && !f->allocated);
    if (fault(f)) return 1;
    f->allocated = 1; f->hprot = 3; f->hmaximum = 7; *a = HELPER; return 0;
}
static int deallocate(void *c, uint32_t a) {
    Fake *f = c; assert(a == HELPER && f->allocated);
    if (fault(f)) return 1;
    f->allocated = 0; return 0;
}
static int protect(void *c, uint32_t a, uint32_t p, int max, int copy) {
    Fake *f = c; assert(f->suspended); if (fault(f)) return 1;
    uint32_t page = f->entry & ~4095u;
    uint32_t *cur = a == page ? &f->prot : &f->hprot;
    uint32_t *maximum = a == page ? &f->maximum : &f->hmaximum;
    assert(a == page || (a == HELPER && f->allocated));
    if (copy) { assert(a == page && (p == 7 || p == 3) && !max); *maximum |= 2; }
    if (max) { *maximum = p; *cur &= p; }
    else { assert(!(p & ~*maximum)); *cur = p; }
    return 0;
}
static int sync_code(void *c, uint32_t a, size_t n) {
    Fake *f = c; assert(f->suspended);
    assert((a == f->entry && n == 4) || (a == HELPER && n == 44)); return fault(f);
}
static void init(Fake *f) {
    memset(f, 0, sizeof(*f)); f->prot = f->maximum = 5; f->entry = ENTRY;
    for (unsigned i = 0; i < sizeof(f->text); ++i) f->original[i] = f->text[i] = (uint8_t)(i + 17);
}
static AhvSpinlockVM vm(Fake *f) {
    AhvSpinlockVM v = {f, suspend_task, resume_task, read_mem, write_mem, region,
                      allocate, deallocate, protect, sync_code}; return v;
}
static AhvSpinlockSpec spec(Fake *f, const uint8_t *code) {
    AhvSpinlockSpec s = {f->entry, f->entry + 16, f->original, sizeof(f->original), code, 0}; return s;
}
int main(void) {
    /* Synthetic guard and helper, containing no firmware. */
    const uint8_t code[44] = {1, 2, 3, 4};
    Fake f; init(&f); AhvSpinlockVM v = vm(&f); AhvSpinlockSpec s = spec(&f, code);
    AhvSpinlockReceipt r = ahv_spinlock_install(&v, &s);
    assert(r.result == AHV_SPINLOCK_INSTALLED && r.helper == HELPER && !r.suspended);
    unsigned success_calls = f.calls;
    assert(!f.suspended && f.allocated && f.prot == 5 && f.maximum == 5);
    assert(f.hprot == 5 && f.hmaximum == 5);
    /* Independent ARM branch encoding: entry PC is address + 8. */
    assert(f.text[0] == 0xfe && f.text[1] == 0xfb && f.text[2] == 0x3f && f.text[3] == 0xea);
    assert(!memcmp(f.text + 4, f.original + 4, sizeof(f.text) - 4));
    assert(!memcmp(f.helper, code, 40));
    assert(f.helper[40] == 0x10 && f.helper[41] == 0x10 && f.helper[42] == 0 && f.helper[43] == 0x30);
    r = ahv_spinlock_install(&v, &s);
    assert(r.result == AHV_SPINLOCK_ALREADY && !f.suspended);
    f.hmaximum = 7;
    r = ahv_spinlock_install(&v, &s);
    assert(r.result == AHV_SPINLOCK_REJECTED && !f.suspended);
    f.hmaximum = 5;
    f.helper[20] ^= 1;
    r = ahv_spinlock_install(&v, &s);
    assert(r.result == AHV_SPINLOCK_REJECTED && !f.suspended);
    for (unsigned fail = 1; fail <= success_calls; ++fail) {
        init(&f); v = vm(&f); s = spec(&f, code); f.fail = fail;
        r = ahv_spinlock_install(&v, &s);
        if (fail == success_calls) {
            assert(r.result == AHV_SPINLOCK_UNSAFE && r.suspended && f.suspended);
        } else {
            assert(r.result == AHV_SPINLOCK_FAILED && !r.suspended && !f.suspended);
            assert(!f.allocated && f.prot == 5 && f.maximum == 5);
            assert(!memcmp(f.text, f.original, sizeof(f.text)));
        }
    }
    init(&f); v = vm(&f); s = spec(&f, code); f.permanent_write_failure = 1;
    r = ahv_spinlock_install(&v, &s);
    assert(r.result == AHV_SPINLOCK_UNSAFE && f.suspended && f.allocated);
    init(&f); v = vm(&f); s = spec(&f, code); f.text[15] ^= 1;
    r = ahv_spinlock_install(&v, &s);
    assert(r.result == AHV_SPINLOCK_REJECTED && !f.suspended && !f.allocated);
    init(&f); v = vm(&f); s = spec(&f, code); s.entry += 2;
    r = ahv_spinlock_install(&v, &s); assert(r.result == AHV_SPINLOCK_INVALID && f.calls == 0);
    /* A real function guard may span pages although only its entry changes. */
    init(&f); f.entry += 4080; v = vm(&f); s = spec(&f, code);
    r = ahv_spinlock_install(&v, &s);
    assert(r.result == AHV_SPINLOCK_INSTALLED && !f.suspended);
    assert(!memcmp(f.text + 4, f.original + 4, sizeof(f.text) - 4));
    /* Legacy read-only submap permissions require an explicit integration
     * assertion that its contained code is executable. Preserve R/R. */
    init(&f); f.prot = f.maximum = 1; v = vm(&f); s = spec(&f, code);
    r = ahv_spinlock_install(&v, &s);
    assert(r.result == AHV_SPINLOCK_FAILED && !f.suspended && !f.allocated);
    s.executable_read_submap = 1;
    r = ahv_spinlock_install(&v, &s);
    assert(r.result == AHV_SPINLOCK_INSTALLED && !f.suspended && f.allocated);
    assert(f.prot == 1 && f.maximum == 1 && f.hprot == 5 && f.hmaximum == 5);
    init(&f); v = vm(&f); s = spec(&f, code); s.executable_read_submap = 2;
    r = ahv_spinlock_install(&v, &s);
    assert(r.result == AHV_SPINLOCK_INVALID && f.calls == 0);
    puts("SPINLOCK_INSTALL_CONTRACT_PASS");
    return 0;
}
