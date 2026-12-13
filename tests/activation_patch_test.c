/* SPDX-License-Identifier: MIT */
#include "activation_patch.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { BASE = 0x1000u, SECOND = 0x2000u, PAGES = 4 };

typedef struct {
    uint8_t memory[PAGES * AHV_ACTIVATION_PATCH_PAGE];
    unsigned calls, fail_call;
    int suspended, permanent_write_failure, ignore_restore_protection;
    uint32_t current[PAGES], maximum[PAGES];
} Fake;

static int fault(Fake *fake)
{
    return ++fake->calls == fake->fail_call;
}

static unsigned page_index(uint32_t address)
{
    assert(address >= BASE && address < BASE + sizeof(((Fake *)0)->memory));
    return (address - BASE) / AHV_ACTIVATION_PATCH_PAGE;
}

static int suspend_task(void *context)
{
    Fake *fake = context;
    if (fault(fake)) return 1;
    assert(!fake->suspended);
    fake->suspended = 1;
    return 0;
}

static int resume_task(void *context)
{
    Fake *fake = context;
    assert(fake->suspended);
    if (fault(fake)) return 1;
    fake->suspended = 0;
    return 0;
}

static int read_task(void *context, uint32_t address, void *output, size_t size)
{
    Fake *fake = context;
    assert(fake->suspended && address >= BASE &&
           address + size <= BASE + sizeof(fake->memory));
    if (fault(fake)) return 1;
    memcpy(output, fake->memory + (address - BASE), size);
    return 0;
}

static int write_task(void *context, uint32_t address, const void *input,
                      size_t size)
{
    Fake *fake = context;
    unsigned page = page_index(address);
    int failed;
    assert(fake->suspended && size == 4 && (fake->current[page] & 2u));
    failed = fault(fake) || fake->permanent_write_failure;
    memcpy(fake->memory + (address - BASE), input, failed ? 2 : size);
    return failed;
}

static int region_task(void *context, uint32_t address, uint32_t *current,
                       uint32_t *maximum)
{
    Fake *fake = context;
    unsigned page = page_index(address);
    if (fault(fake)) return 1;
    *current = fake->current[page];
    *maximum = fake->maximum[page];
    return 0;
}

static int protect_task(void *context, uint32_t address, uint32_t protection,
                        int maximum, int copy)
{
    Fake *fake = context;
    unsigned page = page_index(address);
    assert(fake->suspended && address == BASE + page * AHV_ACTIVATION_PATCH_PAGE);
    if (fault(fake)) return 1;
    if (!copy && fake->ignore_restore_protection) return 0;
    if (copy) {
        assert(!maximum && (protection & 2u));
        fake->maximum[page] |= 2u;
    }
    if (maximum) {
        fake->maximum[page] = protection;
        fake->current[page] &= protection;
    } else {
        assert(!(protection & ~fake->maximum[page]));
        fake->current[page] = protection;
    }
    return 0;
}

static int sync_task(void *context, uint32_t address, size_t size)
{
    Fake *fake = context;
    assert(fake->suspended && !(address & 3u) && size == 4);
    return fault(fake);
}

static void put(Fake *fake, uint32_t address, uint32_t value)
{
    uint8_t *out = fake->memory + (address - BASE);
    for (unsigned i = 0; i < 4; ++i) out[i] = (uint8_t)(value >> (8 * i));
}

static uint32_t get(Fake *fake, uint32_t address)
{
    uint8_t *p = fake->memory + (address - BASE);
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void init(Fake *fake, const AhvActivationPatchWord *words, size_t count)
{
    memset(fake, 0, sizeof(*fake));
    for (unsigned i = 0; i < PAGES; ++i)
        fake->current[i] = fake->maximum[i] = 5;
    for (size_t i = 0; i < count; ++i)
        put(fake, words[i].address, words[i].expected);
}

static AhvActivationPatchVM vm(Fake *fake)
{
    AhvActivationPatchVM result = {
        fake, suspend_task, resume_task, read_task, write_task,
        region_task, protect_task, sync_task
    };
    return result;
}

static void test_four_page_transaction(void)
{
    AhvActivationPatchWord words[AHV_ACTIVATION_PATCH_MAX_WORDS];
    for (unsigned i = 0; i < AHV_ACTIVATION_PATCH_MAX_WORDS; ++i) {
        words[i].address = BASE + (i / 4u) * AHV_ACTIVATION_PATCH_PAGE +
                           (i % 4u) * 4u;
        words[i].expected = 0x10000001u + i;
        words[i].replacement = 0xa0000001u + i;
    }
    AhvActivationPatchSpec spec = {words, AHV_ACTIVATION_PATCH_MAX_WORDS, 0};
    Fake fake;
    init(&fake, words, spec.word_count);
    AhvActivationPatchVM callbacks = vm(&fake);
    AhvActivationPatchReceipt receipt =
        ahv_activation_patch_install(&callbacks, &spec);
    assert(receipt.result == AHV_ACTIVATION_PATCH_INSTALLED);
    assert(receipt.patched_words == spec.word_count && !fake.suspended);
    unsigned success_calls = fake.calls;
    for (unsigned i = 0; i < spec.word_count; ++i)
        assert(get(&fake, words[i].address) == words[i].replacement);
    for (unsigned i = 0; i < PAGES; ++i)
        assert(fake.current[i] == 5 && fake.maximum[i] == 5);
    receipt = ahv_activation_patch_install(&callbacks, &spec);
    assert(receipt.result == AHV_ACTIVATION_PATCH_ALREADY && !fake.suspended);

    /* Inject every callback failure across all four pages. No recoverable
     * failure may leave a partially installed word or writable mapping. */
    for (unsigned fail = 1; fail <= success_calls; ++fail) {
        init(&fake, words, spec.word_count);
        fake.fail_call = fail;
        callbacks = vm(&fake);
        receipt = ahv_activation_patch_install(&callbacks, &spec);
        if (receipt.result == AHV_ACTIVATION_PATCH_UNSAFE) {
            assert(receipt.suspended && fake.suspended);
        } else {
            assert(receipt.result == AHV_ACTIVATION_PATCH_FAILED);
            assert(!receipt.suspended && !fake.suspended);
            for (unsigned i = 0; i < spec.word_count; ++i)
                assert(get(&fake, words[i].address) == words[i].expected);
            for (unsigned i = 0; i < PAGES; ++i)
                assert(fake.current[i] == 5 && fake.maximum[i] == 5);
        }
    }
    init(&fake, words, spec.word_count);
    callbacks = vm(&fake);
    spec.word_count = AHV_ACTIVATION_PATCH_MAX_WORDS + 1u;
    receipt = ahv_activation_patch_install(&callbacks, &spec);
    assert(receipt.result == AHV_ACTIVATION_PATCH_INVALID && fake.calls == 0);
}

int main(void)
{
    const AhvActivationPatchWord words[] = {
        {BASE + 12, 0x11111111u, 0xaaaaaaaau},
        {BASE + 28, 0x22222222u, 0xbbbbbbbbu},
        {SECOND + 4, 0x33333333u, 0xccccccccu}
    };
    AhvActivationPatchSpec spec = {words, 3, 0};
    Fake fake;
    AhvActivationPatchVM callbacks;
    AhvActivationPatchReceipt receipt;

    init(&fake, words, 3);
    callbacks = vm(&fake);
    receipt = ahv_activation_patch_install(&callbacks, &spec);
    assert(receipt.result == AHV_ACTIVATION_PATCH_INSTALLED);
    assert(receipt.patched_words == 3 && !receipt.suspended && !fake.suspended);
    assert(get(&fake, words[0].address) == words[0].replacement);
    assert(get(&fake, words[1].address) == words[1].replacement);
    assert(get(&fake, words[2].address) == words[2].replacement);
    assert(fake.current[0] == 5 && fake.maximum[0] == 5);
    assert(fake.current[1] == 5 && fake.maximum[1] == 5);
    unsigned success_calls = fake.calls;

    receipt = ahv_activation_patch_install(&callbacks, &spec);
    assert(receipt.result == AHV_ACTIVATION_PATCH_ALREADY && !fake.suspended);

    /* Patched bytes in an unexpected writable mapping are not ALREADY. */
    fake.current[0] = fake.maximum[0] = 3;
    receipt = ahv_activation_patch_install(&callbacks, &spec);
    assert(receipt.result == AHV_ACTIVATION_PATCH_FAILED && !fake.suspended);

    init(&fake, words, 3);
    put(&fake, words[1].address, words[1].replacement);
    callbacks = vm(&fake);
    receipt = ahv_activation_patch_install(&callbacks, &spec);
    assert(receipt.result == AHV_ACTIVATION_PATCH_REJECTED && !fake.suspended);
    assert(get(&fake, words[0].address) == words[0].expected);
    assert(get(&fake, words[1].address) == words[1].replacement);

    /* Every one-shot failure either occurs before mutation or completes a
     * verified rollback. The final resume failure is conservatively unsafe. */
    for (unsigned fail = 1; fail <= success_calls; ++fail) {
        init(&fake, words, 3);
        fake.fail_call = fail;
        callbacks = vm(&fake);
        receipt = ahv_activation_patch_install(&callbacks, &spec);
        if (receipt.result == AHV_ACTIVATION_PATCH_UNSAFE) {
            assert(receipt.suspended && fake.suspended);
        } else {
            assert(receipt.result == AHV_ACTIVATION_PATCH_FAILED);
            assert(!receipt.suspended && !fake.suspended);
            for (size_t i = 0; i < 3; ++i)
                assert(get(&fake, words[i].address) == words[i].expected);
            assert(fake.current[0] == 5 && fake.maximum[0] == 5);
            assert(fake.current[1] == 5 && fake.maximum[1] == 5);
        }
    }

    init(&fake, words, 3);
    fake.permanent_write_failure = 1;
    callbacks = vm(&fake);
    receipt = ahv_activation_patch_install(&callbacks, &spec);
    assert(receipt.result == AHV_ACTIVATION_PATCH_UNSAFE);
    assert(receipt.suspended && fake.suspended);

    /* A protection callback that lies about restoration is caught by the
     * region readback and leaves the unverifiable task suspended. */
    init(&fake, words, 3);
    fake.ignore_restore_protection = 1;
    callbacks = vm(&fake);
    receipt = ahv_activation_patch_install(&callbacks, &spec);
    assert(receipt.result == AHV_ACTIVATION_PATCH_UNSAFE);
    assert(receipt.suspended && fake.suspended);
    for (size_t i = 0; i < 3; ++i)
        assert(get(&fake, words[i].address) == words[i].expected);

    init(&fake, words, 3);
    fake.current[0] = fake.maximum[0] = 1;
    fake.current[1] = fake.maximum[1] = 1;
    callbacks = vm(&fake);
    receipt = ahv_activation_patch_install(&callbacks, &spec);
    assert(receipt.result == AHV_ACTIVATION_PATCH_FAILED && !fake.suspended);
    spec.executable_read_submap = 1;
    receipt = ahv_activation_patch_install(&callbacks, &spec);
    assert(receipt.result == AHV_ACTIVATION_PATCH_INSTALLED && !fake.suspended);
    assert(fake.current[0] == 1 && fake.maximum[0] == 1);
    assert(fake.current[1] == 1 && fake.maximum[1] == 1);

    spec.executable_read_submap = 2;
    fake.calls = 0;
    receipt = ahv_activation_patch_install(&callbacks, &spec);
    assert(receipt.result == AHV_ACTIVATION_PATCH_INVALID && fake.calls == 0);
    spec.executable_read_submap = 0;
    AhvActivationPatchWord bad[] = {{BASE + 2, 1, 2}};
    AhvActivationPatchSpec bad_spec = {bad, 1, 0};
    fake.calls = 0;
    receipt = ahv_activation_patch_install(&callbacks, &bad_spec);
    assert(receipt.result == AHV_ACTIVATION_PATCH_INVALID && fake.calls == 0);
    bad[0].address = BASE + 4;
    bad[0].replacement = bad[0].expected;
    receipt = ahv_activation_patch_install(&callbacks, &bad_spec);
    assert(receipt.result == AHV_ACTIVATION_PATCH_INVALID && fake.calls == 0);

    test_four_page_transaction();
    puts("ACTIVATION_PATCH_CONTRACT_PASS");
    return 0;
}
