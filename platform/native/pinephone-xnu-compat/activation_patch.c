/* SPDX-License-Identifier: MIT */
#include "activation_patch.h"

typedef struct {
    uint32_t address;
    uint32_t current;
    uint32_t maximum;
    int attempted;
} PatchPage;

static uint32_t get_word(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void put_word(uint8_t *p, uint32_t word)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(word >> (i * 8));
}

static int restore_pages(const AhvActivationPatchVM *vm, PatchPage *pages,
                         size_t page_count)
{
    int failed = 0;
    for (size_t i = 0; i < page_count; ++i) {
        uint32_t current = 0, maximum = 0;
        if (!pages[i].attempted) continue;
        if (vm->protect(vm->context, pages[i].address, pages[i].current,
                        0, 0)) failed = 1;
        if (vm->protect(vm->context, pages[i].address, pages[i].maximum,
                        1, 0)) failed = 1;
        if (vm->region(vm->context, pages[i].address, &current, &maximum) ||
            current != pages[i].current || maximum != pages[i].maximum)
            failed = 1;
    }
    return failed;
}

AhvActivationPatchReceipt ahv_activation_patch_install(
    const AhvActivationPatchVM *vm, const AhvActivationPatchSpec *spec)
{
    AhvActivationPatchReceipt receipt = {AHV_ACTIVATION_PATCH_INVALID, 0, 0};
    PatchPage pages[AHV_ACTIVATION_PATCH_MAX_WORDS];
    uint8_t bytes[4];
    size_t page_count = 0;
    int all_expected = 1, all_replacement = 1, writes_attempted = 0;

    if (!vm || !spec || !spec->words || !vm->suspend || !vm->resume ||
        !vm->read || !vm->write || !vm->region || !vm->protect ||
        !vm->sync_code || spec->word_count == 0 ||
        spec->word_count > AHV_ACTIVATION_PATCH_MAX_WORDS ||
        (spec->executable_read_submap != 0 &&
         spec->executable_read_submap != 1)) return receipt;
    for (size_t i = 0; i < spec->word_count; ++i) {
        const AhvActivationPatchWord *word = &spec->words[i];
        if ((word->address & 3u) || word->address > UINT32_MAX - 4u ||
            word->expected == word->replacement ||
            (i && word->address <= spec->words[i - 1].address)) return receipt;
    }

    receipt.result = AHV_ACTIVATION_PATCH_FAILED;
    if (vm->suspend(vm->context)) return receipt;
    receipt.suspended = 1;

    for (size_t i = 0; i < spec->word_count; ++i) {
        uint32_t value;
        if (vm->read(vm->context, spec->words[i].address, bytes,
                     sizeof(bytes))) goto done;
        value = get_word(bytes);
        if (value != spec->words[i].expected) all_expected = 0;
        if (value != spec->words[i].replacement) all_replacement = 0;
    }
    if (!all_expected && !all_replacement) {
        receipt.result = AHV_ACTIVATION_PATCH_REJECTED;
        goto done;
    }

    for (size_t i = 0; i < spec->word_count; ++i) {
        uint32_t page = spec->words[i].address & ~(AHV_ACTIVATION_PATCH_PAGE - 1u);
        if (page_count && pages[page_count - 1].address == page) continue;
        pages[page_count].address = page;
        pages[page_count].attempted = 0;
        if (vm->region(vm->context, spec->words[i].address,
                       &pages[page_count].current,
                       &pages[page_count].maximum)) goto done;
        if (!((pages[page_count].current == 5 &&
               (pages[page_count].maximum & 5u) == 5u &&
               !(pages[page_count].maximum & ~7u)) ||
              (spec->executable_read_submap &&
               pages[page_count].current == 1 &&
               pages[page_count].maximum == 1))) goto done;
        ++page_count;
    }
    if (all_replacement) {
        receipt.result = AHV_ACTIVATION_PATCH_ALREADY;
        goto done;
    }

    for (size_t i = 0; i < page_count; ++i) {
        pages[i].attempted = 1;
        if (vm->protect(vm->context, pages[i].address,
                        pages[i].current | 2u, 0, 1)) goto rollback;
    }
    writes_attempted = 1;
    for (size_t i = 0; i < spec->word_count; ++i) {
        put_word(bytes, spec->words[i].replacement);
        if (vm->write(vm->context, spec->words[i].address, bytes,
                      sizeof(bytes))) goto rollback;
    }
    for (size_t i = 0; i < spec->word_count; ++i) {
        if (vm->read(vm->context, spec->words[i].address, bytes,
                     sizeof(bytes)) ||
            get_word(bytes) != spec->words[i].replacement) goto rollback;
    }
    for (size_t i = 0; i < spec->word_count; ++i) {
        if (vm->sync_code(vm->context, spec->words[i].address, 4)) goto rollback;
    }
    if (restore_pages(vm, pages, page_count)) goto rollback;
    receipt.result = AHV_ACTIVATION_PATCH_INSTALLED;
    receipt.patched_words = spec->word_count;
    goto done;

rollback:
    if (writes_attempted) {
        int failed = 0;
        for (size_t i = 0; i < page_count; ++i) {
            if (vm->protect(vm->context, pages[i].address,
                            pages[i].current | 2u, 0, 1)) failed = 1;
        }
        for (size_t i = 0; i < spec->word_count; ++i) {
            put_word(bytes, spec->words[i].expected);
            if (vm->write(vm->context, spec->words[i].address, bytes,
                          sizeof(bytes))) failed = 1;
        }
        for (size_t i = 0; i < spec->word_count; ++i) {
            if (vm->read(vm->context, spec->words[i].address, bytes,
                         sizeof(bytes)) ||
                get_word(bytes) != spec->words[i].expected) failed = 1;
            if (vm->sync_code(vm->context, spec->words[i].address, 4)) failed = 1;
        }
        if (restore_pages(vm, pages, page_count)) failed = 1;
        if (failed) {
            receipt.result = AHV_ACTIVATION_PATCH_UNSAFE;
            return receipt;
        }
    } else if (restore_pages(vm, pages, page_count)) {
        receipt.result = AHV_ACTIVATION_PATCH_UNSAFE;
        return receipt;
    }

done:
    if (vm->resume(vm->context)) receipt.result = AHV_ACTIVATION_PATCH_UNSAFE;
    else receipt.suspended = 0;
    return receipt;
}
