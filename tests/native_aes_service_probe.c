/* SPDX-License-Identifier: MIT
 * Original target-side IOAES integration test. Only public/synthetic inputs.
 * The 16-byte CBC answer is NIST SP 800-38A F.2.1. The 8192-byte pattern
 * ciphertext FNV-1a was independently computed with OpenSSL AES-128-CBC.
 * This checksum is an equality diagnostic, not an authentication mechanism.
 */
#include <stdint.h>
#include "service.h"

typedef uint32_t (*bytes_fn)(void *, uint32_t, void *, uint32_t);
typedef int32_t (*submit_fn)(void *, void *, void *, uint32_t, const void *,
                             uint32_t, const void *, uint32_t, uint32_t,
                             void *, void *);
static uint32_t transfer(void *descriptor, unsigned slot, uint32_t offset,
                          void *data, uint32_t bytes)
{
    uintptr_t *table = *(uintptr_t **)descriptor;
    return ((bytes_fn)table[slot / 4])(descriptor, offset, data, bytes);
}
static void release(void *object, const AhvAesServiceLayout *layout)
{
    if (object) ((void (*)(void *))(*(uintptr_t **)object)[layout->descriptor_release_slot / 4])(object);
}
static void reset_iv(uint8_t iv[16])
{
    for (unsigned i = 0; i < 16; ++i) iv[i] = (uint8_t)i;
}

unsigned ahv_aes_service_known_answer_test_with_layout(
    void *object, void *(*allocate)(uint32_t, uint32_t, uint32_t),
    const AhvAesServiceLayout *layout);

unsigned ahv_aes_service_known_answer_test(
    void *object, void *(*allocate)(uint32_t, uint32_t, uint32_t))
{
    return ahv_aes_service_known_answer_test_with_layout(object, allocate,
                                                        &ahv_aes_legacy_layout);
}

unsigned ahv_aes_service_known_answer_test_with_layout(
    void *object, void *(*allocate)(uint32_t, uint32_t, uint32_t),
    const AhvAesServiceLayout *layout)
{
    if (!object || !allocate || !ahv_aes_service_layout_valid(layout)) return 1;
    static const uint8_t key[16] = {0x2b,0x7e,0x15,0x16,0x28,0xae,0xd2,0xa6,0xab,0xf7,0x15,0x88,0x09,0xcf,0x4f,0x3c};
    static const uint8_t plain[16] = {0x6b,0xc1,0xbe,0xe2,0x2e,0x40,0x9f,0x96,0xe9,0x3d,0x7e,0x11,0x73,0x93,0x17,0x2a};
    static const uint8_t cipher[16] = {0x76,0x49,0xab,0xac,0x81,0x19,0xb2,0x46,0xce,0xe9,0x8e,0x9b,0x12,0xe9,0x19,0x7d};
    uint32_t spec[10];
    for (unsigned i = 0; i < 10; ++i) spec[i] = 0;
    spec[0] = 128;
    for (unsigned i = 0; i < 16; ++i) ((uint8_t *)(spec + 1))[i] = key[i];
    uint8_t iv[16], buffer[64];
    /* These fixtures are read and rewritten by the CPU between submissions.
     * Use bidirectional descriptors; Out-only descriptors reject CPU writes. */
    void *input = allocate(0x13, 8192, 32);
    void *output = allocate(0x13, 8192, 32);
    void *read_only = allocate(0x12, 16, 32);
    unsigned result = 2;
    if (!input || !output || !read_only) goto done;
    submit_fn submit = (submit_fn)(*(uintptr_t **)object)[layout->perform_slot / 4];
    for (unsigned direction = 0; direction < 2; ++direction) {
        for (unsigned i = 0; i < 16; ++i) buffer[i] = direction ? cipher[i] : plain[i];
        if (transfer(input, layout->descriptor_write_slot, 0, buffer, 16) != 16) { result = 3; goto done; }
        reset_iv(iv);
        if (submit(object,input,output,16,iv,direction,spec,0,0,0,0)) { result = 4 + direction; goto done; }
        if (transfer(output,layout->descriptor_read_slot,0,buffer,16) != 16) { result = 6; goto done; }
        for (unsigned i = 0; i < 16; ++i)
            if (buffer[i] != (direction ? plain[i] : cipher[i])) { result = 7 + direction; goto done; }
    }
    /* The service must preserve the descriptor's prepared read-only policy. */
    uint8_t before[16];
    if (transfer(read_only,layout->descriptor_read_slot,0,before,16) != 16) { result = 21; goto done; }
    reset_iv(iv);
    if ((uint32_t)submit(object,input,read_only,16,iv,0,spec,0,0,0,0) != 0xe00002bcu) { result = 22; goto done; }
    if (transfer(read_only,layout->descriptor_read_slot,0,buffer,16) != 16) { result = 23; goto done; }
    for (unsigned i = 0; i < 16; ++i)
        if (buffer[i] != before[i]) { result = 24; goto done; }
    for (unsigned selector = 1000; selector <= 2000; selector += 1000) {
        spec[9] = selector;
        for (unsigned i = 0; i < 16; ++i) buffer[i] = 0xa5;
        if (transfer(output,layout->descriptor_write_slot,0,buffer,16) != 16) { result = 9; goto done; }
        reset_iv(iv);
        if ((uint32_t)submit(object,input,output,16,iv,0,spec,0,0,0,0) != 0xe00002c1u) { result = 10; goto done; }
        if (transfer(output,layout->descriptor_read_slot,0,buffer,16) != 16) { result = 11; goto done; }
        for (unsigned i = 0; i < 16; ++i)
            if (buffer[i] != 0xa5) { result = 12; goto done; }
    }
    spec[9] = 0;
    for (unsigned at = 0; at < 8192; at += sizeof(buffer)) {
        for (unsigned i = 0; i < sizeof(buffer); ++i) buffer[i] = (uint8_t)((at+i)*13+7);
        if (transfer(input,layout->descriptor_write_slot,at,buffer,sizeof(buffer)) != sizeof(buffer)) { result = 13; goto done; }
    }
    reset_iv(iv);
    if (submit(object,input,output,8192,iv,0,spec,0,0,0,0)) { result = 14; goto done; }
    uint32_t hash = 2166136261u;
    for (unsigned at = 0; at < 8192; at += sizeof(buffer)) {
        if (transfer(output,layout->descriptor_read_slot,at,buffer,sizeof(buffer)) != sizeof(buffer)) { result = 15; goto done; }
        for (unsigned i = 0; i < sizeof(buffer); ++i) hash = (hash ^ buffer[i]) * 16777619u;
        if (transfer(input,layout->descriptor_write_slot,at,buffer,sizeof(buffer)) != sizeof(buffer)) { result = 16; goto done; }
    }
    if (hash != 0x26593484u) { result = 17; goto done; }
    reset_iv(iv);
    if (submit(object,input,output,8192,iv,1,spec,0,0,0,0)) { result = 18; goto done; }
    for (unsigned at = 0; at < 8192; at += sizeof(buffer)) {
        if (transfer(output,layout->descriptor_read_slot,at,buffer,sizeof(buffer)) != sizeof(buffer)) { result = 19; goto done; }
        for (unsigned i = 0; i < sizeof(buffer); ++i)
            if (buffer[i] != (uint8_t)((at+i)*13+7)) { result = 20; goto done; }
    }
    result = 0;
done:
    release(input, layout); release(output, layout); release(read_only, layout);
    return result;
}
