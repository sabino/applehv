/* SPDX-License-Identifier: MIT */
#include "camera_memory.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define ROOT 0x50000000u
#define TABLE 0x50004000u
#define BASE 0xe1000000u
typedef struct { uint32_t l1[4096], l2[1024]; unsigned reads, fault; } Fixture;
static int read_table(void *ctx, uint32_t pa, uint32_t *value)
{
    Fixture *f = ctx;
    assert(pa >= ROOT && pa < 0x57400000u && !(pa & 3u));
    if (++f->reads == f->fault) return -1;
    if (pa < TABLE) *value = f->l1[(pa - ROOT) / 4u];
    else if (pa < TABLE + sizeof(f->l2)) *value = f->l2[(pa - TABLE) / 4u];
    else return -1;
    return 0;
}
static void initialize(Fixture *f)
{
    memset(f, 0, sizeof(*f));
    for (unsigned i = 0; i < 3; ++i) f->l1[(BASE >> 20) + i] = (TABLE + i * 1024u) | 1u;
    for (unsigned i = 0; i < 768; ++i) f->l2[i] = (0x59000000u + i * 4096u) | 0x1eu;
}
static int check(Fixture *f)
{ return ahv_camera_check_cached_ring(read_table, f, ROOT, 2, 0x00d0382d, BASE); }
int main(void)
{
    Fixture f; initialize(&f); assert(check(&f) == 0);
    /* Check the last page too; a valid first page does not validate a ring. */
    f.l2[767] ^= 0x1000; assert(check(&f) == AHV_CAMERA_MEMORY_MAPPING);
    initialize(&f); f.l2[371] = 0x59173012u;
    assert(check(&f) == AHV_CAMERA_MEMORY_MAPPING); /* Device */
    initialize(&f); f.l2[371] |= 0x200u;
    assert(check(&f) == AHV_CAMERA_MEMORY_MAPPING); /* read-only */
    initialize(&f); f.l1[BASE >> 20] = 0x59000002u;
    assert(check(&f) == AHV_CAMERA_MEMORY_MAPPING); /* section */
    initialize(&f); f.l1[(BASE >> 20) + 1] = 0x59000001u;
    assert(check(&f) == AHV_CAMERA_MEMORY_TABLE); /* table outside RAM */
    initialize(&f); f.l1[0xc90] = 0x59000002u;
    assert(check(&f) == AHV_CAMERA_MEMORY_ALIAS);
    initialize(&f); f.l1[0xc92] = (TABLE + 3072u) | 1u;
    assert(check(&f) == 0); /* a coarse table containing only faults is absent */
    f.l2[1023] = 0x592ff012u; assert(check(&f) == AHV_CAMERA_MEMORY_ALIAS);
    initialize(&f); f.fault = 100; assert(check(&f) == AHV_CAMERA_MEMORY_TABLE);
    initialize(&f);
    assert(ahv_camera_check_cached_ring(read_table, &f, ROOT, 0x80000002u, 0x00d0382d, BASE) == AHV_CAMERA_MEMORY_CONTEXT);
    assert(ahv_camera_check_cached_ring(read_table, &f, ROOT, 2, 0x10d0382d, BASE) == AHV_CAMERA_MEMORY_CONTEXT);
    assert(ahv_camera_check_cached_ring(read_table, &f, ROOT, 2, 0x00d03829, BASE) == AHV_CAMERA_MEMORY_CONTEXT);
    assert(ahv_camera_check_cached_ring(read_table, &f, ROOT, 2, 0x00d0382d, 0xfffff000u) == AHV_CAMERA_MEMORY_ARGUMENT);
    assert(ahv_camera_check_cached_ring(read_table, &f, ROOT, 2, 0x00d0382d, 0xc9000000u) == AHV_CAMERA_MEMORY_ARGUMENT);
    assert(ahv_camera_check_cached_ring(NULL, &f, ROOT, 2, 0x00d0382d, BASE) == AHV_CAMERA_MEMORY_ARGUMENT);
    puts("camera cached-ring mapping guards passed");
    return 0;
}
