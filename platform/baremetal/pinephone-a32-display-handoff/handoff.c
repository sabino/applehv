/* SPDX-License-Identifier: MIT */
#include "handoff.h"

#include <stddef.h>

_Static_assert(sizeof(AhvFbHandoff) == AHV_FB_HANDOFF_BYTES, "handoff ABI");
_Static_assert(offsetof(AhvFbHandoff, framebuffer_base) == 16, "fb ABI");
_Static_assert(offsetof(AhvFbHandoff, journal_base) == 40, "journal ABI");

static bool valid_range(uint32_t base, uint32_t size)
{
    return size != 0 && (uint64_t)base + size <= UINT64_C(0x100000000);
}

static bool overlaps(uint32_t base_a, uint32_t size_a,
                     uint32_t base_b, uint32_t size_b)
{
    return (uint64_t)base_a < (uint64_t)base_b + size_b &&
           (uint64_t)base_b < (uint64_t)base_a + size_a;
}

bool ahv_fb_handoff_validate(const AhvFbHandoff *h,
                             uint32_t descriptor_physical)
{
    uint64_t visible_bytes;
    if (h == NULL || descriptor_physical != AHV_A32_DESCRIPTOR_BASE ||
        h->magic != AHV_FB_HANDOFF_MAGIC ||
        h->version != AHV_FB_HANDOFF_VERSION ||
        h->size_bytes != AHV_FB_HANDOFF_BYTES ||
        h->flags != AHV_FB_HANDOFF_FLAGS ||
        h->format != AHV_FB_FORMAT_XRGB8888 ||
        h->width != 720 || h->height != 1440 || h->stride_bytes != 2880 ||
        h->journal_base != AHV_A32_JOURNAL_BASE ||
        h->journal_bytes != AHV_A32_JOURNAL_BYTES ||
        h->payload_base != AHV_A32_PAYLOAD_BASE ||
        h->payload_bytes != AHV_A32_PAYLOAD_BYTES ||
        h->stack_base != AHV_A32_STACK_BASE ||
        h->stack_bytes != AHV_A32_STACK_BYTES ||
        (h->framebuffer_base & 3u) != 0) {
        return false;
    }
    visible_bytes = (uint64_t)(h->height - 1u) * h->stride_bytes +
                    (uint64_t)h->width * 4u;
    if (!valid_range(h->framebuffer_base, h->framebuffer_allocation_bytes) ||
        visible_bytes > h->framebuffer_allocation_bytes ||
        h->framebuffer_base < UINT32_C(0x40000000) ||
        overlaps(h->framebuffer_base, h->framebuffer_allocation_bytes,
                 AHV_A32_PAYLOAD_BASE, AHV_A32_PAYLOAD_BYTES) ||
        overlaps(h->framebuffer_base, h->framebuffer_allocation_bytes,
                 AHV_A32_STACK_BASE, AHV_A32_STACK_BYTES) ||
        overlaps(h->framebuffer_base, h->framebuffer_allocation_bytes,
                 AHV_A32_DESCRIPTOR_BASE, AHV_A32_DESCRIPTOR_BYTES) ||
        overlaps(h->framebuffer_base, h->framebuffer_allocation_bytes,
                 AHV_A32_JOURNAL_BASE, AHV_A32_JOURNAL_BYTES)) {
        return false;
    }
    return true;
}
