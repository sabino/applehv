/* SPDX-License-Identifier: MIT; original synthetic partition identifiers. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "partition_policy.h"

int main(void)
{
    const uint32_t ids[] = {0, 1, 2, 3, 128, UINT32_MAX};
    const uint32_t values[] = {0, 1, 0x80000000u, UINT32_MAX};
    for (unsigned i = 0; i < sizeof(ids) / sizeof(ids[0]); i++)
        for (unsigned j = 0; j < sizeof(values) / sizeof(values[0]); j++) {
            uint32_t result = ahv_partition_policy_writable(ids[i], values[j]);
            assert(result == (ids[i] == 1 ? 0u : values[j]));
        }
#if AHV_PARTITION_POLICY_DIAGNOSTICS
    assert(ahv_partition_policy_stats.root.calls == 4);
    assert(ahv_partition_policy_stats.data.calls == 4);
    assert(ahv_partition_policy_stats.other.calls == 16);
    assert(ahv_partition_policy_stats.root.original_writable == UINT32_MAX);
    assert(ahv_partition_policy_stats.root.resulting_writable == 0);
    assert(ahv_partition_policy_stats.root.last_partition_id == 1);
    assert(ahv_partition_policy_stats.data.original_writable == UINT32_MAX);
    assert(ahv_partition_policy_stats.data.resulting_writable == UINT32_MAX);
    assert(ahv_partition_policy_stats.data.last_partition_id == 2);
    assert(ahv_partition_policy_stats.other.last_partition_id == UINT32_MAX);
    ahv_partition_policy_stats.root.calls = UINT32_MAX - 1u;
    assert(ahv_partition_policy_writable(1, 1) == 0);
    assert(ahv_partition_policy_stats.root.calls == UINT32_MAX);
    assert(ahv_partition_policy_writable(1, 0) == 0);
    assert(ahv_partition_policy_stats.root.calls == UINT32_MAX);
#else
    assert(ahv_partition_policy_stats.root.calls == 0);
    assert(ahv_partition_policy_stats.data.calls == 0);
    assert(ahv_partition_policy_stats.other.calls == 0);
#endif
    puts("partition policy restriction and diagnostics: PASS");
    return 0;
}
