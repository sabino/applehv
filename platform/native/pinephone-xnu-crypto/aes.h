/* SPDX-License-Identifier: MIT
 * Original bounded CBC adapter. Firmware routines are injected, never copied.
 */
#ifndef AHV_NATIVE_AES_H
#define AHV_NATIVE_AES_H
#include <stdint.h>
#include <stddef.h>
#define AHV_AES_BLOCK_BYTES 16u
#define AHV_AES_CONTEXT_BYTES 244u
#define AHV_AES_MAX_BYTES (1024u * 1024u)

typedef struct {
    void (*encrypt_key)(const void *key, int bits, void *context);
    void (*decrypt_key)(const void *key, int bits, void *context);
    void (*encrypt_cbc)(const void *input, const void *iv, int blocks,
                        void *output, const void *context);
    void (*decrypt_cbc)(const void *input, const void *iv, int blocks,
                        void *output, const void *context);
} AhvAesBindings;

typedef struct {
    const void *input;
    void *output;
    size_t bytes;
    const void *key;
    uint32_t key_bits;
    uint32_t key_selector; /* Only zero: explicitly supplied key. */
    uint32_t decrypt;      /* Exactly zero or one. */
    uint8_t *iv;           /* Updated to last ciphertext block on success. */
} AhvAesRequest;

typedef enum {
    AHV_AES_OK = 0,
    AHV_AES_BAD_ARGUMENT,
    AHV_AES_UNAVAILABLE_KEY,
    AHV_AES_OVERLAP,
} AhvAesStatus;

/* Kernel pointers must already be validated/mapped by the service boundary.
 * Exact in-place operation and unaligned buffers are supported. Partial
 * overlap and IV/output overlap are rejected. No padding is performed.
 * No UID, GID, derived device key or hardware-key capability is supplied.
 */
AhvAesStatus ahv_aes_cbc(const AhvAesBindings *api, const AhvAesRequest *request);
#endif
