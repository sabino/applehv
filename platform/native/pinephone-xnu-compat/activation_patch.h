/* SPDX-License-Identifier: MIT */
#ifndef AHV_ACTIVATION_PATCH_H
#define AHV_ACTIVATION_PATCH_H
#include <stddef.h>
#include <stdint.h>

#define AHV_ACTIVATION_PATCH_PAGE 4096u
#define AHV_ACTIVATION_PATCH_MAX_WORDS 16u

/* These callbacks operate on one retained task/map. suspend must keep every
 * task thread stopped until resume. protect(copy=1) must establish a private
 * COW mapping; maximum=1 changes the maximum protection. */
typedef struct {
    void *context;
    int (*suspend)(void *);
    int (*resume)(void *);
    int (*read)(void *, uint32_t, void *, size_t);
    int (*write)(void *, uint32_t, const void *, size_t);
    int (*region)(void *, uint32_t, uint32_t *, uint32_t *);
    int (*protect)(void *, uint32_t, uint32_t, int maximum, int copy);
    int (*sync_code)(void *, uint32_t, size_t);
} AhvActivationPatchVM;

/* Words are little-endian ARM instructions. Callers keep firmware-specific
 * addresses and values in private integration data. Sites must be unique and
 * strictly increasing. */
typedef struct {
    uint32_t address;
    uint32_t expected;
    uint32_t replacement;
} AhvActivationPatchWord;

typedef struct {
    const AhvActivationPatchWord *words;
    size_t word_count;
    /* Opt in only when the integrator has independently established that a
     * legacy R/R submap contains executable text. */
    int executable_read_submap;
} AhvActivationPatchSpec;

typedef enum {
    AHV_ACTIVATION_PATCH_INVALID = 0,
    AHV_ACTIVATION_PATCH_INSTALLED,
    AHV_ACTIVATION_PATCH_ALREADY,
    AHV_ACTIVATION_PATCH_REJECTED,
    AHV_ACTIVATION_PATCH_FAILED,
    /* The caller must not resume or release a task whose rollback could not
     * be read-verified. */
    AHV_ACTIVATION_PATCH_UNSAFE
} AhvActivationPatchResult;

typedef struct {
    AhvActivationPatchResult result;
    size_t patched_words;
    int suspended;
} AhvActivationPatchReceipt;

/* Atomically install a small, exact-build in-memory decision patch. The
 * caller supplies any broader image guard; every listed word is checked here.
 * A mixed original/replacement state is rejected. ALREADY also requires the
 * expected executable mapping. Every failure after mutation restores and
 * read-verifies all original words and mapping protections. */
AhvActivationPatchReceipt ahv_activation_patch_install(
    const AhvActivationPatchVM *, const AhvActivationPatchSpec *);
#endif
