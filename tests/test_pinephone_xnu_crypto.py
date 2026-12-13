"""Host-side contract tests for the original bounded AES CBC adapter.

The injected mock is reversible test plumbing, not an AES implementation and
not evidence of cryptographic correctness. QEMU known-answer checks cover the
kernel's actual software AES routines separately.
"""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
AES_DIR = ROOT / 'platform/native/pinephone-xnu-crypto'


HARNESS = r'''#include "aes.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    unsigned enc_key_calls;
    unsigned dec_key_calls;
    unsigned enc_cbc_calls;
    unsigned dec_cbc_calls;
    int bad_callback_args;
    int expected_bits;
    const uint8_t *expected_key;
    size_t expected_key_bytes;
} Audit;

static Audit audit;

static void set_key(const void *key, int bits, void *context, uint8_t mode)
{
    uint8_t *ctx = context;
    size_t bytes = (size_t)bits / 8;
    if (bits != audit.expected_bits || bytes != audit.expected_key_bytes ||
        memcmp(key, audit.expected_key, bytes) != 0) {
        audit.bad_callback_args = 1;
    }
    memcpy(ctx, key, bytes);
    ctx[128] = (uint8_t)bytes;
    ctx[129] = mode;
}

static void mock_encrypt_key(const void *key, int bits, void *context)
{
    audit.enc_key_calls++;
    set_key(key, bits, context, 1);
}

static void mock_decrypt_key(const void *key, int bits, void *context)
{
    audit.dec_key_calls++;
    set_key(key, bits, context, 2);
}

static void mock_transform(const void *input, const void *iv, int blocks,
                           void *output, const void *context, uint8_t mode)
{
    const uint8_t *in = input;
    const uint8_t *chain = iv;
    const uint8_t *ctx = context;
    uint8_t *out = output;
    if (blocks != 1 || ctx[129] != mode ||
        ctx[128] != audit.expected_key_bytes) {
        audit.bad_callback_args = 1;
    }
    for (unsigned i = 0; i < AHV_AES_BLOCK_BYTES; ++i) {
        out[i] = in[i] ^ chain[i] ^ ctx[i] ^ 0xa5u;
    }
}

static void mock_encrypt_cbc(const void *input, const void *iv, int blocks,
                             void *output, const void *context)
{
    audit.enc_cbc_calls++;
    mock_transform(input, iv, blocks, output, context, 1);
}

static void mock_decrypt_cbc(const void *input, const void *iv, int blocks,
                             void *output, const void *context)
{
    audit.dec_cbc_calls++;
    mock_transform(input, iv, blocks, output, context, 2);
}

static AhvAesBindings api = {
    mock_encrypt_key, mock_decrypt_key, mock_encrypt_cbc, mock_decrypt_cbc
};

static void reset_audit(const uint8_t *key, int bits)
{
    memset(&audit, 0, sizeof(audit));
    audit.expected_bits = bits;
    audit.expected_key = key;
    audit.expected_key_bytes = (size_t)bits / 8;
}

static void transform_block(const uint8_t input[16], const uint8_t iv[16],
                            const uint8_t *key, uint8_t output[16])
{
    for (unsigned i = 0; i < 16; ++i) {
        output[i] = input[i] ^ iv[i] ^ key[i] ^ 0xa5u;
    }
}

static void reference_encrypt(const uint8_t *input, size_t bytes,
                              const uint8_t *key, const uint8_t initial_iv[16],
                              uint8_t *output, uint8_t final_iv[16])
{
    uint8_t chain[16];
    memcpy(chain, initial_iv, sizeof(chain));
    for (size_t offset = 0; offset < bytes; offset += 16) {
        transform_block(input + offset, chain, key, output + offset);
        memcpy(chain, output + offset, sizeof(chain));
    }
    memcpy(final_iv, chain, sizeof(chain));
}

static void test_encrypt_decrypt_multiblock_unaligned(void)
{
    uint8_t key_storage[34], iv_storage[19], input_storage[35];
    uint8_t output_storage[39], encrypted[32], final_iv[16];
    uint8_t decoded_storage[37], iv_dec_storage[19];
    uint8_t *key = key_storage + 1;
    uint8_t *iv = iv_storage + 1;
    uint8_t *input = input_storage + 1;
    uint8_t *output = output_storage + 3;
    uint8_t *decoded = decoded_storage + 1;
    uint8_t *iv_dec = iv_dec_storage + 1;
    uint8_t initial_iv[16];
    for (unsigned i = 0; i < 32; ++i) key[i] = (uint8_t)(0x31u + i);
    for (unsigned i = 0; i < 32; ++i) input[i] = (uint8_t)(0x80u + i);
    for (unsigned i = 0; i < 16; ++i) iv[i] = (uint8_t)(i * 3u + 5u);
    memcpy(initial_iv, iv, sizeof(initial_iv));
    memset(output_storage, 0xcc, sizeof(output_storage));

    reset_audit(key, 256);
    reference_encrypt(input, 32, key, initial_iv, encrypted, final_iv);
    AhvAesRequest request = {
        input, output, 32, key, 256, 0, 0, iv
    };
    assert(ahv_aes_cbc(&api, &request) == AHV_AES_OK);
    assert(memcmp(output, encrypted, sizeof(encrypted)) == 0);
    assert(memcmp(iv, final_iv, sizeof(final_iv)) == 0);
    assert(audit.enc_key_calls == 1 && audit.dec_key_calls == 0);
    assert(audit.enc_cbc_calls == 2 && audit.dec_cbc_calls == 0);
    assert(!audit.bad_callback_args);

    memset(iv_dec_storage, 0x5a, sizeof(iv_dec_storage));
    memcpy(iv_dec, initial_iv, sizeof(initial_iv));
    memset(decoded_storage, 0xdd, sizeof(decoded_storage));
    reset_audit(key, 256);
    request = (AhvAesRequest){
        encrypted, decoded, 32, key, 256, 0, 1, iv_dec
    };
    assert(ahv_aes_cbc(&api, &request) == AHV_AES_OK);
    assert(memcmp(decoded, input, 32) == 0);
    assert(memcmp(iv_dec, encrypted + 16, 16) == 0);
    assert(audit.enc_key_calls == 0 && audit.dec_key_calls == 1);
    assert(audit.enc_cbc_calls == 0 && audit.dec_cbc_calls == 2);
    assert(!audit.bad_callback_args);
}

static void test_exact_in_place_encrypt_and_decrypt(void)
{
    uint8_t key[16], buffer_storage[36], iv_storage[18], initial_iv[16];
    uint8_t expected[32], final_iv[16];
    uint8_t *buffer = buffer_storage + 1;
    uint8_t *iv = iv_storage + 1;
    uint8_t plaintext[32];
    for (unsigned i = 0; i < sizeof(key); ++i) key[i] = (uint8_t)(i + 7u);
    for (unsigned i = 0; i < sizeof(plaintext); ++i) {
        plaintext[i] = (uint8_t)(i * 5u + 3u);
    }
    for (unsigned i = 0; i < 16; ++i) iv[i] = (uint8_t)(0xf0u - i);
    memcpy(initial_iv, iv, 16);
    memcpy(buffer, plaintext, 32);
    reference_encrypt(plaintext, 32, key, initial_iv, expected, final_iv);

    reset_audit(key, 128);
    AhvAesRequest request = {buffer, buffer, 32, key, 128, 0, 0, iv};
    assert(ahv_aes_cbc(&api, &request) == AHV_AES_OK);
    assert(memcmp(buffer, expected, 32) == 0);
    assert(memcmp(iv, final_iv, 16) == 0);
    assert(!audit.bad_callback_args);

    memcpy(iv, initial_iv, 16);
    reset_audit(key, 128);
    request.decrypt = 1;
    assert(ahv_aes_cbc(&api, &request) == AHV_AES_OK);
    assert(memcmp(buffer, plaintext, 32) == 0);
    assert(memcmp(iv, expected + 16, 16) == 0);
    assert(!audit.bad_callback_args);
}

static void test_unavailable_key_and_invalid_requests(void)
{
    uint8_t key[32] = {0}, iv[16], output[48];
    uint8_t before[48];
    memset(iv, 0x42, sizeof(iv));
    memset(output, 0xa7, sizeof(output));
    memcpy(before, output, sizeof(output));
    reset_audit(key, 128);
    AhvAesRequest request = {
        NULL, output, 16, NULL, 999, 1, 9, iv
    };
    assert(ahv_aes_cbc(&api, &request) == AHV_AES_UNAVAILABLE_KEY);
    assert(!memcmp(output, before, sizeof(output)));
    assert(audit.enc_key_calls == 0 && audit.dec_key_calls == 0 &&
           audit.enc_cbc_calls == 0 && audit.dec_cbc_calls == 0);

    request = (AhvAesRequest){output, output, 15, key, 128, 0, 0, iv};
    assert(ahv_aes_cbc(&api, &request) == AHV_AES_BAD_ARGUMENT);
    request.bytes = 16; request.key_bits = 127;
    assert(ahv_aes_cbc(&api, &request) == AHV_AES_BAD_ARGUMENT);
    request.key_bits = 128; request.decrypt = 2;
    assert(ahv_aes_cbc(&api, &request) == AHV_AES_BAD_ARGUMENT);
    request.decrypt = 0; request.bytes = AHV_AES_MAX_BYTES + 16u;
    assert(ahv_aes_cbc(&api, &request) == AHV_AES_BAD_ARGUMENT);
    request.bytes = 16; request.key = NULL;
    assert(ahv_aes_cbc(&api, &request) == AHV_AES_BAD_ARGUMENT);
    request.key = key; request.iv = NULL;
    assert(ahv_aes_cbc(&api, &request) == AHV_AES_BAD_ARGUMENT);
    request.iv = iv; request.input = (const void *)(uintptr_t)(UINTPTR_MAX - 7u);
    request.output = output;
    assert(ahv_aes_cbc(&api, &request) == AHV_AES_BAD_ARGUMENT);
    assert(!memcmp(output, before, sizeof(output)));
    assert(audit.enc_key_calls == 0 && audit.dec_key_calls == 0 &&
           audit.enc_cbc_calls == 0 && audit.dec_cbc_calls == 0);
}

static void test_overlap_and_zero_length(void)
{
    uint8_t key[16] = {0}, storage[64], iv[16];
    uint8_t before[64];
    memset(storage, 0x69, sizeof(storage));
    memset(iv, 0x17, sizeof(iv));
    memcpy(before, storage, sizeof(storage));
    reset_audit(key, 128);
    AhvAesRequest request = {
        storage + 1, storage + 9, 32, key, 128, 0, 0, iv
    };
    assert(ahv_aes_cbc(&api, &request) == AHV_AES_OVERLAP);
    assert(!memcmp(storage, before, sizeof(storage)));
    request = (AhvAesRequest){storage + 1, storage + 1, 16, key, 128,
                              0, 0, storage + 8};
    assert(ahv_aes_cbc(&api, &request) == AHV_AES_OVERLAP);
    assert(!memcmp(storage, before, sizeof(storage)));
    assert(audit.enc_key_calls == 0 && audit.dec_key_calls == 0 &&
           audit.enc_cbc_calls == 0 && audit.dec_cbc_calls == 0);

    uint8_t iv_before[16];
    memcpy(iv_before, iv, sizeof(iv));
    request = (AhvAesRequest){NULL, NULL, 0, key, 128, 0, 0, iv};
    assert(ahv_aes_cbc(&api, &request) == AHV_AES_OK);
    assert(!memcmp(iv, iv_before, sizeof(iv)));
    assert(audit.enc_key_calls == 0 && audit.dec_key_calls == 0 &&
           audit.enc_cbc_calls == 0 && audit.dec_cbc_calls == 0);
}

int main(void)
{
    test_encrypt_decrypt_multiblock_unaligned();
    test_exact_in_place_encrypt_and_decrypt();
    test_unavailable_key_and_invalid_requests();
    test_overlap_and_zero_length();
    puts("aes_adapter_mock_test: PASS (mock semantics only; not AES correctness)");
    return 0;
}
'''


class PinephoneXnuCryptoTest(unittest.TestCase):
    def test_original_adapter_host_mock_contract(self):
        compiler = shutil.which('cc')
        if not compiler:
            self.skipTest('host C compiler unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            temp = Path(temporary)
            harness = temp / 'aes_adapter_test.c'
            executable = temp / 'aes_adapter_test'
            harness.write_text(HARNESS)
            subprocess.run([
                compiler, '-std=c11', '-Wall', '-Wextra', '-Werror', '-pedantic',
                '-I', str(AES_DIR), str(AES_DIR / 'aes.c'), str(harness),
                '-o', str(executable),
            ], check=True, capture_output=True, text=True)
            result = subprocess.run([str(executable)], check=True,
                                    capture_output=True, text=True)
        self.assertIn('aes_adapter_mock_test: PASS', result.stdout)
        self.assertIn('not AES correctness', result.stdout)


if __name__ == '__main__':
    unittest.main()
