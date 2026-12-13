/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_MEMORY_H
#define AHV_CAMERA_MEMORY_H
#include <stdint.h>

typedef int (*AhvCameraReadTable)(void *, uint32_t, uint32_t *);
enum {
    AHV_CAMERA_MEMORY_OK = 0,
    AHV_CAMERA_MEMORY_ARGUMENT = -1,
    AHV_CAMERA_MEMORY_CONTEXT = -2,
    AHV_CAMERA_MEMORY_TABLE = -3,
    AHV_CAMERA_MEMORY_MAPPING = -4,
    AHV_CAMERA_MEMORY_ALIAS = -5
};
/* Read-only validation of the original PinePhone's exclusive camera
 * reservation, before any CPU access or DMA. Requires short descriptors,
 * TTBR1 split N=2, TEX remapping off, and writable normal WB small pages.
 * The early linear alias must be absent. The caller owns the only mapping,
 * must prevent further aliases and must perform per-buffer DMA cache sync.
 * read_table receives physical addresses only within the reviewed table RAM.
 * This function never writes page tables or changes cache attributes. */
int ahv_camera_check_cached_ring(AhvCameraReadTable, void *, uint32_t ttbr1,
                                 uint32_t ttbcr, uint32_t sctlr,
                                 uint32_t virtual_base);
#endif
