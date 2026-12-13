/* SPDX-License-Identifier: MIT */
#include "spinlock_install.h"

static int equal(const uint8_t *a, const uint8_t *b, size_t n)
{
    for (size_t i = 0; i < n; ++i) if (a[i] != b[i]) return 0;
    return 1;
}
static uint32_t word(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void put(uint8_t *p, uint32_t w)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(w >> (i * 8));
}
static int branch(uint32_t from, uint32_t to, uint8_t *out)
{
    int64_t delta = (int64_t)to - ((int64_t)from + 8);
    if ((to & 3u) || delta < -33554432 || delta > 33554428) return 0;
    put(out, 0xea000000u | ((uint32_t)(delta / 4) & 0x00ffffffu));
    return 1;
}

AhvSpinlockReceipt ahv_spinlock_install(const AhvSpinlockVM *v,
                                      const AhvSpinlockSpec *s)
{
    AhvSpinlockReceipt r = {AHV_SPINLOCK_INVALID, 0, 0};
    uint8_t before[AHV_SPINLOCK_GUARD_MAX], code[AHV_SPINLOCK_CODE_BYTES];
    uint8_t check[AHV_SPINLOCK_GUARD_MAX], redirect[4];
    uint32_t current = 0, maximum = 0, writable = 0, page;
    int protection_attempted = 0, write_attempted = 0;
    if (!v || !s || !s->expected || !s->code || !v->suspend || !v->resume ||
        !v->read || !v->write || !v->region || !v->allocate_near ||
        !v->deallocate || !v->protect || !v->sync_code ||
        (s->entry & 3u) || (s->slow & 3u) || s->entry < 8 ||
        s->expected_bytes < 4 || s->expected_bytes > sizeof(before) ||
        s->entry > UINT32_MAX - s->expected_bytes ||
        (s->executable_read_submap != 0 && s->executable_read_submap != 1)) return r;
    for (size_t i = 0; i < sizeof(code); ++i) code[i] = s->code[i];
    put(code + sizeof(code) - 4, s->slow);
    page = s->entry & ~4095u;
    r.result = AHV_SPINLOCK_FAILED;
    if (v->suspend(v->context)) return r;
    r.suspended = 1;
    if (v->read(v->context, s->entry, before, s->expected_bytes)) goto done;
    if (!equal(before, s->expected, s->expected_bytes)) {
        /* A copied/forked installation is accepted only after its complete
         * helper, continuation and RX mapping have been read-checked. */
        uint32_t b = word(before), target = 0, prot = 0, max = 0;
        int32_t offset = (int32_t)((b & 0xffffffu) << 8) / 64;
        if ((b & 0xff000000u) == 0xea000000u) target = s->entry + 8 + offset;
        if (target && !(target & 4095u) &&
            equal(before + 4, s->expected + 4, s->expected_bytes - 4) &&
            !v->read(v->context, target, check, sizeof(code)) &&
            equal(check, code, sizeof(code)) &&
            !v->region(v->context, target, &prot, &max) && prot == 5 && max == 5) {
            r.result = AHV_SPINLOCK_ALREADY;
            r.helper = target;
        } else r.result = AHV_SPINLOCK_REJECTED;
        goto done;
    }
    if (v->region(v->context, s->entry, &current, &maximum)) goto done;
    if (!((current == 5 && (maximum & 5u) == 5 && !(maximum & ~7u)) ||
          (s->executable_read_submap && current == 1 && maximum == 1))) goto done;
    writable = current | 2u;
    if (v->allocate_near(v->context, s->entry, &r.helper)) goto done;
    if (!r.helper || (r.helper & 4095u) || r.helper == page ||
        !branch(s->entry, r.helper, redirect)) goto rollback;
    if (v->write(v->context, r.helper, code, sizeof(code)) ||
        v->read(v->context, r.helper, check, sizeof(code)) ||
        !equal(code, check, sizeof(code)) ||
        v->sync_code(v->context, r.helper, sizeof(code)) ||
        v->protect(v->context, r.helper, 5, 0, 0) ||
        v->protect(v->context, r.helper, 5, 1, 0)) goto rollback;
    protection_attempted = 1;
    if (v->protect(v->context, page, writable, 0, 1)) goto rollback;
    write_attempted = 1;
    if (v->write(v->context, s->entry, redirect, sizeof(redirect)) ||
        v->read(v->context, s->entry, check, s->expected_bytes) ||
        !equal(redirect, check, 4) ||
        !equal(before + 4, check + 4, s->expected_bytes - 4) ||
        v->sync_code(v->context, s->entry, 4) ||
        v->protect(v->context, page, current, 0, 0) ||
        v->protect(v->context, page, maximum, 1, 0)) goto rollback;
    r.result = AHV_SPINLOCK_INSTALLED;
    goto done;

rollback:
    if (write_attempted) {
        /* The failed step may already have restored RX: re-enable private
         * writing before restoring the original instruction. */
        if (v->protect(v->context, page, writable, 0, 1) ||
            v->write(v->context, s->entry, before, 4) ||
            v->read(v->context, s->entry, check, s->expected_bytes) ||
            !equal(before, check, s->expected_bytes) ||
            v->sync_code(v->context, s->entry, 4)) {
            r.result = AHV_SPINLOCK_UNSAFE;
            return r;
        }
    }
    if (protection_attempted &&
        (v->protect(v->context, page, current, 0, 0) ||
         v->protect(v->context, page, maximum, 1, 0))) {
        r.result = AHV_SPINLOCK_UNSAFE;
        return r;
    }
    if (r.helper && v->deallocate(v->context, r.helper)) {
        r.result = AHV_SPINLOCK_UNSAFE;
        return r;
    }
    r.helper = 0;
done:
    if (v->resume(v->context)) r.result = AHV_SPINLOCK_UNSAFE;
    else r.suspended = 0;
    return r;
}
