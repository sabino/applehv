/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_STORAGE_PARTITION_POLICY_H
#define APPLEHV_STORAGE_PARTITION_POLICY_H
#include <stdint.h>

/* This restricts the root child only; every other input is returned exactly. */
uint32_t ahv_partition_policy_writable(uint32_t partition_id,
                                      uint32_t original_writable);

/* Optional fixed-size diagnostic records, outside the storage bootstrap ABI.
 * Fields are atomic, but a live snapshot may span updates from different calls.
 * Read after partition discovery is quiescent when relating fields to counts.
 */
typedef struct {
    uint32_t calls;
    uint32_t original_writable;
    uint32_t resulting_writable;
    uint32_t last_partition_id;
} AhvPartitionPolicyRecord;

typedef struct {
    AhvPartitionPolicyRecord root;
    AhvPartitionPolicyRecord data;
    AhvPartitionPolicyRecord other;
} AhvPartitionPolicyStats;

extern AhvPartitionPolicyStats ahv_partition_policy_stats;
#endif
