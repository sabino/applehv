/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../platform/native/pinephone-xnu-display/display.h"

static AhvDisplaySurface surface(void *pixels, uint32_t width,
                                uint32_t height, uint32_t stride,
                                uint64_t length)
{
    AhvDisplaySurface result = {
        .pixels = pixels,
        .width = width,
        .height = height,
        .stride_bytes = stride,
        .buffer_length = length,
        .format = AHV_DISPLAY_PIXEL_XRGB8888,
    };
    return result;
}

static void test_rows_copy_and_padding(void)
{
    uint8_t source_bytes[36];
    uint8_t destination_bytes[48];
    memset(source_bytes, 0xa1, sizeof(source_bytes));
    memset(destination_bytes, 0x5c, sizeof(destination_bytes));

    /* 2x3 visible pixels, source rows padded to 12 and destination to 16. */
    for (uint32_t row = 0; row < 3; ++row) {
        for (uint32_t byte = 0; byte < 8; ++byte) {
            source_bytes[row * 12u + byte] = (uint8_t)(row * 19u + byte);
        }
    }
    AhvDisplaySurface source = surface(source_bytes, 2, 3, 12, 32);
    AhvDisplaySurface destination = surface(destination_bytes, 2, 3, 16, 40);

    assert(ahv_display_present(&source, &destination) == AHV_DISPLAY_OK);
    for (uint32_t row = 0; row < 3; ++row) {
        for (uint32_t byte = 0; byte < 8; ++byte) {
            assert(destination_bytes[row * 16u + byte] ==
                   source_bytes[row * 12u + byte]);
        }
        if (row != 2) {
            for (uint32_t byte = 8; byte < 16; ++byte) {
                assert(destination_bytes[row * 16u + byte] == 0x5c);
            }
        }
    }
    for (uint32_t byte = 40; byte < sizeof(destination_bytes); ++byte) {
        assert(destination_bytes[byte] == 0x5c);
    }
}

static void test_exact_self_present_is_noop(void)
{
    uint8_t bytes[24];
    uint8_t expected[sizeof(bytes)];
    for (uint32_t i = 0; i < sizeof(bytes); ++i) {
        bytes[i] = (uint8_t)(i * 11u + 7u);
    }
    memcpy(expected, bytes, sizeof(bytes));
    AhvDisplaySurface source = surface(bytes, 2, 2, 12, sizeof(bytes));
    AhvDisplaySurface destination = source;
    assert(ahv_display_present(&source, &destination) == AHV_DISPLAY_OK);
    assert(memcmp(bytes, expected, sizeof(bytes)) == 0);
}

static void assert_rejected_without_mutation(AhvDisplayResult expected_result,
                                             AhvDisplaySurface *source,
                                             AhvDisplaySurface *destination,
                                             uint8_t *observed,
                                             const uint8_t *expected,
                                             uint32_t length)
{
    assert(ahv_display_present(source, destination) == expected_result);
    assert(memcmp(observed, expected, length) == 0);
}

static void test_invalid_layouts_and_no_partial_writes(void)
{
    uint8_t source_bytes[64];
    uint8_t destination_bytes[64];
    uint8_t expected_source[sizeof(source_bytes)];
    uint8_t expected_destination[sizeof(destination_bytes)];
    memset(source_bytes, 0x37, sizeof(source_bytes));
    memset(destination_bytes, 0x82, sizeof(destination_bytes));
    memcpy(expected_source, source_bytes, sizeof(source_bytes));
    memcpy(expected_destination, destination_bytes, sizeof(destination_bytes));

    AhvDisplaySurface source = surface(source_bytes, 2, 2, 8, 16);
    AhvDisplaySurface destination = surface(destination_bytes, 2, 2, 8, 15);
    assert_rejected_without_mutation(AHV_DISPLAY_BUFFER_TOO_SMALL, &source,
                                     &destination, destination_bytes,
                                     expected_destination,
                                     sizeof(destination_bytes));

    destination = surface(destination_bytes, 2, 2, 7, 64);
    assert_rejected_without_mutation(AHV_DISPLAY_INVALID, &source,
                                     &destination, destination_bytes,
                                     expected_destination,
                                     sizeof(destination_bytes));

    destination = surface(destination_bytes, 2, 2, 8, 64);
    destination.format = (AhvDisplayPixelFormat)99;
    assert_rejected_without_mutation(AHV_DISPLAY_UNSUPPORTED, &source,
                                     &destination, destination_bytes,
                                     expected_destination,
                                     sizeof(destination_bytes));

    destination = surface(destination_bytes, 3, 2, 12, 24);
    assert_rejected_without_mutation(AHV_DISPLAY_DIMENSION_MISMATCH, &source,
                                     &destination, destination_bytes,
                                     expected_destination,
                                     sizeof(destination_bytes));

    source.width = 0;
    assert_rejected_without_mutation(AHV_DISPLAY_INVALID, &source,
                                     &destination, destination_bytes,
                                     expected_destination,
                                     sizeof(destination_bytes));
    source = surface(source_bytes, 2, 2, 8, 16);
    destination.pixels = 0;
    assert_rejected_without_mutation(AHV_DISPLAY_INVALID, &source,
                                     &destination, destination_bytes,
                                     expected_destination,
                                     sizeof(destination_bytes));
    assert(memcmp(source_bytes, expected_source, sizeof(source_bytes)) == 0);
}

static void test_overlaps_are_rejected(void)
{
    uint8_t bytes[48];
    uint8_t expected[sizeof(bytes)];
    for (uint32_t i = 0; i < sizeof(bytes); ++i) {
        bytes[i] = (uint8_t)(i + 1u);
    }
    memcpy(expected, bytes, sizeof(bytes));

    AhvDisplaySurface source = surface(bytes, 2, 2, 8, 16);
    AhvDisplaySurface destination = surface(bytes + 4, 2, 2, 8, 16);
    assert_rejected_without_mutation(AHV_DISPLAY_OVERLAP, &source,
                                     &destination, bytes, expected,
                                     sizeof(bytes));

    /* Same base with a different row layout is not an exact self-present. */
    destination = surface(bytes, 2, 2, 12, 20);
    assert_rejected_without_mutation(AHV_DISPLAY_OVERLAP, &source,
                                     &destination, bytes, expected,
                                     sizeof(bytes));
}

static void test_address_range_overflow(void)
{
    uint8_t source_byte[4] = {1, 2, 3, 4};
    uint8_t destination_byte[4] = {5, 6, 7, 8};
    uint8_t expected_destination[sizeof(destination_byte)];
    memcpy(expected_destination, destination_byte, sizeof(destination_byte));
    AhvDisplaySurface source = surface(source_byte, 1, 1, 4, 4);
    AhvDisplaySurface destination = surface(destination_byte, 1, 1, 4, 4);
    source.pixels = (void *)(uintptr_t)(UINTPTR_MAX - 1u);
    assert_rejected_without_mutation(AHV_DISPLAY_OVERFLOW, &source,
                                     &destination, destination_byte,
                                     expected_destination,
                                     sizeof(destination_byte));
}

static void test_destination_metadata_may_be_overwritten(void)
{
    uint8_t source_bytes[128];
    union {
        AhvDisplaySurface metadata;
        uint8_t bytes[128];
    } destination_backing;
    memset(source_bytes, 0, sizeof(source_bytes));
    memset(destination_backing.bytes, 0xcc,
           sizeof(destination_backing.bytes));

    const uint32_t width =
        (uint32_t)((sizeof(AhvDisplaySurface) + 3u) / 4u);
    const uint32_t row_bytes = width * 4u;
    const uint32_t stride = row_bytes + 4u;
    const uint32_t height = 2;
    const uint32_t required = (height - 1u) * stride + row_bytes;
    for (uint32_t i = 0; i < required; ++i) {
        source_bytes[i] = (uint8_t)(i * 13u + 5u);
    }

    AhvDisplaySurface source = surface(source_bytes, width, height, stride,
                                       required);
    destination_backing.metadata = surface(destination_backing.bytes,
                                           width, height, stride, required);
    assert(ahv_display_present(&source, &destination_backing.metadata) ==
           AHV_DISPLAY_OK);
    for (uint32_t row = 0; row < height; ++row) {
        for (uint32_t byte = 0; byte < row_bytes; ++byte) {
            assert(destination_backing.bytes[row * stride + byte] ==
                   source_bytes[row * stride + byte]);
        }
    }
}

static uint32_t pixel(const uint8_t *bytes, uint32_t stride,
                      uint32_t x, uint32_t y)
{
    uint32_t value;
    memcpy(&value, bytes + y * stride + x * 4u, sizeof(value));
    return value;
}

static void test_centered_2x_row_and_fill(void)
{
    uint32_t input[] = {0x00112233u, 0x00445566u};
    uint8_t output[4u * 28u + 8u];
    memset(output, 0xa5, sizeof(output));
    AhvDisplaySurface source = surface(input, 2, 1, 8, sizeof(input));
    AhvDisplaySurface destination = surface(output, 6, 4, 28,
                                            sizeof(output));
    assert(ahv_display_fill(&destination, 0x00000000u) == AHV_DISPLAY_OK);
    for (uint32_t y = 0; y < 4u; ++y) {
        for (uint32_t x = 0; x < 6u; ++x) {
            assert(pixel(output, 28u, x, y) == 0u);
        }
        assert(output[y * 28u + 24u] == 0xa5u);
    }
    assert(output[4u * 28u] == 0xa5u);
    assert(ahv_display_present_row_2x(&source, &destination, 1, 1) ==
           AHV_DISPLAY_OK);
    for (uint32_t y = 1; y <= 2; ++y) {
        assert(pixel(output, 28u, 0, y) == 0u);
        assert(pixel(output, 28u, 1, y) == input[0]);
        assert(pixel(output, 28u, 2, y) == input[0]);
        assert(pixel(output, 28u, 3, y) == input[1]);
        assert(pixel(output, 28u, 4, y) == input[1]);
        assert(pixel(output, 28u, 5, y) == 0u);
    }
    uint8_t snapshot[sizeof(output)];
    memcpy(snapshot, output, sizeof(output));
    assert(ahv_display_present_row_2x(&source, &destination, 3, 1) ==
           AHV_DISPLAY_DIMENSION_MISMATCH);
    assert(ahv_display_present_row_2x(&source, &destination, 1, 3) ==
           AHV_DISPLAY_DIMENSION_MISMATCH);
    assert(memcmp(snapshot, output, sizeof(output)) == 0);
}

static void test_aligned_pixel_copy_matches_unaligned_fallback(void)
{
    uint32_t input[] = {0x00112233u, 0xff445566u, 0x778899aau,
                        0x00010203u, 0x00fedcbau};
    uint32_t aligned[40];
    uint8_t unaligned[sizeof(aligned) + 1u];
    uint8_t unaligned_input[sizeof(input) + 1u];
    memset(aligned, 0xa5, sizeof(aligned));
    memset(unaligned, 0xa5, sizeof(unaligned));
    memcpy(unaligned_input + 1u, input, sizeof(input));
    AhvDisplaySurface source = surface(input, 5, 1, 20, sizeof(input));
    AhvDisplaySurface source_unaligned = surface(
        unaligned_input + 1u, 5, 1, 20, sizeof(input));
    AhvDisplaySurface fast = surface(aligned, 10, 4, 40,
                                     sizeof(aligned));
    AhvDisplaySurface slow = surface(unaligned + 1u, 10, 4, 40,
                                     sizeof(aligned));
    assert(ahv_display_present_row_2x(&source, &fast, 0, 1) ==
           AHV_DISPLAY_OK);
    assert(ahv_display_present_row_2x(&source_unaligned, &slow, 0, 1) ==
           AHV_DISPLAY_OK);
    assert(unaligned[0] == 0xa5u);
    assert(memcmp(aligned, unaligned + 1u, sizeof(aligned)) == 0);
    for (uint32_t x = 0; x < 5u; ++x) {
        assert(pixel((const uint8_t *)aligned, 40, 2u * x, 1) == input[x]);
        assert(pixel((const uint8_t *)aligned, 40, 2u * x + 1u, 2) ==
               input[x]);
    }
}

static void test_mapped_surface_copy_alignment_and_bounds(void)
{
    uint32_t source[5] = {0x00112233u, 0x44556677u, 0x8899aabbu,
                          0xccddeeffu, 0x12345678u};
    uint32_t aligned[6];
    uint8_t unaligned_source[sizeof(source) + 2u];
    uint8_t unaligned_destination[sizeof(source) + 2u];
    memset(aligned, 0xa5, sizeof(aligned));
    memset(unaligned_source, 0x5a, sizeof(unaligned_source));
    memset(unaligned_destination, 0xa5, sizeof(unaligned_destination));
    memcpy(unaligned_source + 1u, source, sizeof(source));

    ahv_display_copy_mapped(source, aligned, sizeof(source));
    ahv_display_copy_mapped(unaligned_source + 1u,
                            unaligned_destination + 1u, sizeof(source));
    assert(memcmp(aligned, source, sizeof(source)) == 0);
    assert(memcmp(unaligned_destination + 1u, source,
                  sizeof(source)) == 0);
    assert(((uint8_t *)aligned)[sizeof(source)] == 0xa5u);
    assert(unaligned_destination[0] == 0xa5u);
    assert(unaligned_destination[sizeof(source) + 1u] == 0xa5u);

    memset(aligned, 0xa5, sizeof(aligned));
    ahv_display_copy_mapped(source, aligned, sizeof(source) - 1u);
    assert(memcmp(aligned, source, sizeof(source) - 1u) == 0);
    assert(((uint8_t *)aligned)[sizeof(source) - 1u] == 0xa5u);
}

int main(void)
{
    test_rows_copy_and_padding();
    test_exact_self_present_is_noop();
    test_invalid_layouts_and_no_partial_writes();
    test_overlaps_are_rejected();
    test_address_range_overflow();
    test_destination_metadata_may_be_overwritten();
    test_centered_2x_row_and_fill();
    test_aligned_pixel_copy_matches_unaligned_fallback();
    test_mapped_surface_copy_alignment_and_bounds();
    puts("native_display_test: PASS");
    return 0;
}
