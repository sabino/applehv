/* SPDX-License-Identifier: MIT */
#include "partition_policy.h"

#ifndef AHV_PARTITION_POLICY_DIAGNOSTICS
#define AHV_PARTITION_POLICY_DIAGNOSTICS 0
#endif

_Static_assert(sizeof(AhvPartitionPolicyRecord) == 16, "Diagnostic record ABI");
_Static_assert(sizeof(AhvPartitionPolicyStats) == 48, "Diagnostic table ABI");
AhvPartitionPolicyStats ahv_partition_policy_stats;

#if AHV_PARTITION_POLICY_DIAGNOSTICS
static void record(AhvPartitionPolicyRecord *entry, uint32_t partition_id,
                   uint32_t original, uint32_t result)
{
    __atomic_store_n(&entry->original_writable, original, __ATOMIC_RELAXED);
    __atomic_store_n(&entry->resulting_writable, result, __ATOMIC_RELAXED);
    __atomic_store_n(&entry->last_partition_id, partition_id, __ATOMIC_RELAXED);
    uint32_t count = __atomic_load_n(&entry->calls, __ATOMIC_RELAXED);
    while (count != UINT32_MAX &&
           !__atomic_compare_exchange_n(&entry->calls, &count, count + 1u, 1,
                                        __ATOMIC_RELEASE, __ATOMIC_RELAXED)) {}
}
#endif

uint32_t ahv_partition_policy_writable(uint32_t partition_id,
                                      uint32_t original_writable)
{
    uint32_t result = partition_id == 1u ? 0u : original_writable;
#if AHV_PARTITION_POLICY_DIAGNOSTICS
    AhvPartitionPolicyRecord *entry = partition_id == 1u ?
        &ahv_partition_policy_stats.root : partition_id == 2u ?
        &ahv_partition_policy_stats.data : &ahv_partition_policy_stats.other;
    record(entry, partition_id, original_writable, result);
#endif
    return result;
}
