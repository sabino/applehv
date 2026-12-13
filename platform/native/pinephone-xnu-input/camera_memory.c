/* SPDX-License-Identifier: MIT */
#include "camera_memory.h"
#include <stddef.h>

static int table_word(AhvCameraReadTable read, void *ctx, uint32_t pa,
                      uint32_t *value)
{
    if (pa < 0x50000000u || pa >= 0x57400000u || (pa & 3u))
        return AHV_CAMERA_MEMORY_TABLE;
    return read(ctx, pa, value) ? AHV_CAMERA_MEMORY_TABLE : 0;
}
static int page(AhvCameraReadTable read, void *ctx, uint32_t root,
                 uint32_t va, uint32_t *pte)
{
    uint32_t l1;
    int rc = table_word(read, ctx, root + ((va >> 20) * 4u), &l1);
    if (rc) return rc;
    if (!(l1 & 3u)) { *pte = 0; return 0; }
    if ((l1 & 3u) != 1u) return AHV_CAMERA_MEMORY_MAPPING;
    return table_word(read, ctx, (l1 & ~0x3ffu) + (((va >> 12) & 255u) * 4u), pte);
}
int ahv_camera_check_cached_ring(AhvCameraReadTable read, void *ctx,
                                 uint32_t ttbr1, uint32_t ttbcr,
                                 uint32_t sctlr, uint32_t va)
{
    const uint32_t size = 0x300000u, alias = 0xc9000000u;
    if (!read || (va & 4095u) || va < 0x40000000u || va > UINT32_MAX - size ||
        (va < alias + size && alias < va + size))
        return AHV_CAMERA_MEMORY_ARGUMENT;
    /* M/C/I/XP set, TRE/AFE clear: the descriptor's C/B bits have their
     * architectural meaning and access flags use the legacy AP encoding. */
    if (ttbcr != 2u || (sctlr & 0x30801005u) != 0x00801005u)
        return AHV_CAMERA_MEMORY_CONTEXT;
    uint32_t root = ttbr1 & ~0x3fffu;
    if (root < 0x50000000u || root > 0x573fc000u)
        return AHV_CAMERA_MEMORY_TABLE;
    for (uint32_t offset = 0; offset < size; offset += 4096u) {
        uint32_t pte;
        int rc = page(read, ctx, root, va + offset, &pte);
        if (rc) return rc;
        if (pte != ((0x59000000u + offset) | 0x1eu))
            return AHV_CAMERA_MEMORY_MAPPING;
        rc = page(read, ctx, root, alias + offset, &pte);
        if (rc) return rc == AHV_CAMERA_MEMORY_MAPPING ? AHV_CAMERA_MEMORY_ALIAS : rc;
        if (pte & 3u) return AHV_CAMERA_MEMORY_ALIAS;
    }
    return 0;
}
