/* SPDX-License-Identifier: MIT */
#ifndef AHV_STORAGE_WINDOW_H
#define AHV_STORAGE_WINDOW_H
#include <stdint.h>

typedef struct {
    uint32_t physical_blocks, first_block, blocks;
} AhvStorageWindow;

/* A zero count selects the whole medium and requires a zero origin. */
int ahv_storage_window_init(AhvStorageWindow *window, uint32_t physical_blocks,
                            uint32_t first_block, uint32_t blocks);
/* Failed validation leaves the output unchanged. */
int ahv_storage_window_translate(const AhvStorageWindow *window,
                                 uint64_t logical_block, uint32_t *physical_block);
#endif
