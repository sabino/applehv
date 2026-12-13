/* SPDX-License-Identifier: MIT */
#include "window.h"

int ahv_storage_window_init(AhvStorageWindow *window, uint32_t physical_blocks,
                            uint32_t first_block, uint32_t blocks)
{
    if (!window || !physical_blocks || (!blocks && first_block)) return 0;
    if (!blocks) blocks = physical_blocks;
    if (first_block >= physical_blocks || blocks > physical_blocks - first_block)
        return 0;
    *window = (AhvStorageWindow){physical_blocks, first_block, blocks};
    return 1;
}

int ahv_storage_window_translate(const AhvStorageWindow *window,
                                 uint64_t logical_block, uint32_t *physical_block)
{
    if (!window || !physical_block || !window->blocks ||
        window->first_block >= window->physical_blocks ||
        window->blocks > window->physical_blocks - window->first_block ||
        logical_block >= window->blocks) return 0;
    *physical_block = window->first_block + (uint32_t)logical_block;
    return 1;
}
