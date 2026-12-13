/* SPDX-License-Identifier: MIT */
#include "handoff.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static AhvFbHandoff fixture(void)
{
    return (AhvFbHandoff){
        .magic = AHV_FB_HANDOFF_MAGIC,
        .version = AHV_FB_HANDOFF_VERSION,
        .size_bytes = AHV_FB_HANDOFF_BYTES,
        .flags = AHV_FB_HANDOFF_FLAGS,
        .framebuffer_base = 0x41000000u,
        .framebuffer_allocation_bytes = 0x003f4800u,
        .width = 720,
        .height = 1440,
        .stride_bytes = 2880,
        .format = AHV_FB_FORMAT_XRGB8888,
        .journal_base = AHV_A32_JOURNAL_BASE,
        .journal_bytes = AHV_A32_JOURNAL_BYTES,
        .payload_base = AHV_A32_PAYLOAD_BASE,
        .payload_bytes = AHV_A32_PAYLOAD_BYTES,
        .stack_base = AHV_A32_STACK_BASE,
        .stack_bytes = AHV_A32_STACK_BYTES,
    };
}

static void test_valid_and_versioned_fields(void)
{
    AhvFbHandoff h = fixture();
    assert(sizeof h == 64);
    assert(ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
    assert(!ahv_fb_handoff_validate(0, AHV_A32_DESCRIPTOR_BASE));
    assert(!ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE + 4));
    h.version++;
    assert(!ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
    h = fixture(); h.flags = 1;
    assert(!ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
    h = fixture(); h.format = 2;
    assert(!ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
    h = fixture(); h.journal_base = 0x28000;
    assert(!ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
}

static void test_geometry_capacity_and_overflow(void)
{
    AhvFbHandoff h = fixture();
    h.framebuffer_allocation_bytes--;
    assert(!ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
    h = fixture(); h.width = 719;
    assert(!ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
    h = fixture(); h.stride_bytes = 2876;
    assert(!ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
    h = fixture(); h.framebuffer_base = 0x40000001u;
    assert(!ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
    h = fixture(); h.framebuffer_base = 0xfff00000u;
    assert(!ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
    h = fixture(); h.framebuffer_base = 0x3ffffffcu;
    assert(!ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
}

static void test_reserved_regions_and_adjacency(void)
{
    AhvFbHandoff h = fixture();
    h.framebuffer_base = AHV_A32_PAYLOAD_BASE - 0x003f4800u;
    assert(ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
    h.framebuffer_base += 4;
    assert(!ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
    h = fixture(); h.framebuffer_base = AHV_A32_STACK_BASE;
    assert(!ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
    h = fixture(); h.framebuffer_base = AHV_A32_DESCRIPTOR_BASE;
    assert(!ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
    h = fixture(); h.payload_bytes = 0x20000;
    assert(!ahv_fb_handoff_validate(&h, AHV_A32_DESCRIPTOR_BASE));
}

int main(void)
{
    test_valid_and_versioned_fields();
    test_geometry_capacity_and_overflow();
    test_reserved_regions_and_adjacency();
    puts("A32_DISPLAY_HANDOFF_PASS");
    return 0;
}
