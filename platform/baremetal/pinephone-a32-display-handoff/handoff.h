/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_A32_DISPLAY_HANDOFF_H
#define APPLEHV_PINEPHONE_A32_DISPLAY_HANDOFF_H

#include <stdbool.h>
#include <stdint.h>

#define AHV_FB_HANDOFF_MAGIC 0x42464841u /* "AHFB" in little-endian memory */
#define AHV_FB_HANDOFF_VERSION 1u
#define AHV_FB_HANDOFF_BYTES 64u
#define AHV_FB_HANDOFF_FLAGS 3u /* EL1 MMU off, EL1 data cache off */
#define AHV_FB_FORMAT_XRGB8888 1u
#define AHV_A32_PAYLOAD_BASE 0x43000000u
#define AHV_A32_PAYLOAD_BYTES 0x00010000u
#define AHV_A32_STACK_BASE 0x430f0000u
#define AHV_A32_STACK_BYTES 0x00010000u
#define AHV_A32_DESCRIPTOR_BASE 0x43200000u
#define AHV_A32_DESCRIPTOR_BYTES 0x00001000u
#define AHV_A32_JOURNAL_BASE 0x00012000u
#define AHV_A32_JOURNAL_BYTES 0x00001000u

/* Exactly 16 little-endian words. r0 points to this record at fixed PA. */
typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t size_bytes;
    uint32_t flags;
    uint32_t framebuffer_base;
    uint32_t framebuffer_allocation_bytes;
    uint32_t width;
    uint32_t height;
    uint32_t stride_bytes;
    uint32_t format;
    uint32_t journal_base;
    uint32_t journal_bytes;
    uint32_t payload_base;
    uint32_t payload_bytes;
    uint32_t stack_base;
    uint32_t stack_bytes;
} AhvFbHandoff;

/* Value checks only; producer must also reserve the named physical regions. */
bool ahv_fb_handoff_validate(const AhvFbHandoff *handoff,
                             uint32_t descriptor_physical);

#endif
