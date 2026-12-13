/* SPDX-License-Identifier: MIT */
#include "aes.h"

static void copy_bytes(void *destination, const void *source, size_t bytes)
{
    uint8_t *out = destination;
    const uint8_t *in = source;
    for (size_t i = 0; i < bytes; ++i) out[i] = in[i];
}

static void erase(void *pointer, size_t bytes)
{
    volatile uint8_t *out = pointer;
    for (size_t i = 0; i < bytes; ++i) out[i] = 0;
}

static int valid_range(const void *pointer, size_t bytes)
{
    return pointer && bytes <= UINTPTR_MAX - (uintptr_t)pointer;
}

static int overlaps(const void *left, size_t a, const void *right, size_t b)
{
    return a && b && (uintptr_t)left < (uintptr_t)right + b &&
           (uintptr_t)right < (uintptr_t)left + a;
}

AhvAesStatus ahv_aes_cbc(const AhvAesBindings *api, const AhvAesRequest *request)
{
    if (!api || !request) return AHV_AES_BAD_ARGUMENT;
    /* Refuse unavailable device-key selectors before dereferencing buffers. */
    if (request->key_selector != 0) return AHV_AES_UNAVAILABLE_KEY;
    if (!api->encrypt_key || !api->decrypt_key || !api->encrypt_cbc ||
        !api->decrypt_cbc || request->decrypt > 1 ||
        (request->key_bits != 128 && request->key_bits != 192 &&
         request->key_bits != 256) || request->bytes > AHV_AES_MAX_BYTES ||
        request->bytes % AHV_AES_BLOCK_BYTES ||
        !valid_range(request->key, request->key_bits / 8) ||
        !valid_range(request->iv, AHV_AES_BLOCK_BYTES))
        return AHV_AES_BAD_ARGUMENT;
    if (!request->bytes) return AHV_AES_OK;
    if (!valid_range(request->input, request->bytes) ||
        !valid_range(request->output, request->bytes))
        return AHV_AES_BAD_ARGUMENT;
    if ((request->input != request->output &&
         overlaps(request->input, request->bytes, request->output, request->bytes)) ||
        overlaps(request->iv, AHV_AES_BLOCK_BYTES, request->output, request->bytes))
        return AHV_AES_OVERLAP;

    /* The old routines consume word-aligned key, context, IV and blocks. */
    uint32_t context[(AHV_AES_CONTEXT_BYTES + 3) / 4];
    uint32_t key[8], iv[4], input[4], output[4];
    erase(context, sizeof(context));
    erase(key, sizeof(key));
    copy_bytes(key, request->key, request->key_bits / 8);
    copy_bytes(iv, request->iv, sizeof(iv));
    if (request->decrypt) api->decrypt_key(key, (int)request->key_bits, context);
    else api->encrypt_key(key, (int)request->key_bits, context);
    for (size_t offset = 0; offset < request->bytes; offset += AHV_AES_BLOCK_BYTES) {
        copy_bytes(input, (const uint8_t *)request->input + offset, sizeof(input));
        if (request->decrypt) {
            api->decrypt_cbc(input, iv, 1, output, context);
            copy_bytes(iv, input, sizeof(iv));
        } else {
            api->encrypt_cbc(input, iv, 1, output, context);
            copy_bytes(iv, output, sizeof(iv));
        }
        copy_bytes((uint8_t *)request->output + offset, output, sizeof(output));
    }
    copy_bytes(request->iv, iv, sizeof(iv));
    erase(context, sizeof(context));
    erase(key, sizeof(key));
    erase(iv, sizeof(iv));
    erase(input, sizeof(input));
    erase(output, sizeof(output));
    return AHV_AES_OK;
}
