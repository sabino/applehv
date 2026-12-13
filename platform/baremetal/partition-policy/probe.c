/* SPDX-License-Identifier: MIT; no firmware or physical device input. */
#include <stdint.h>
#include "partition_policy.h"

typedef struct { uint32_t registers[14], apsr; } Input;
typedef struct { uint32_t registers[14], apsr, sp; } Output;
void partition_probe_invoke(const Input *, Output *, uint32_t);

static void print(const char *text)
{
    volatile uint32_t *uart = (volatile uint32_t *)0x09000000u;
    while (*text) *uart = (uint8_t)*text++;
}

static uint32_t expected_flags(uint32_t original, uint32_t assigned)
{
#if AHV_PARTITION_REPLAY_SETS_FLAGS
    return (original & 0x080f0000u) | (assigned & 0x80000000u) |
           (assigned == 0 ? 0x40000000u : 0u);
#else
    (void)assigned;
    return original & 0xf80f0000u;
#endif
}

void partition_probe_main(void)
{
    static const uint32_t ids[] = {1, 2, 0, 3, UINT32_MAX};
    static const uint32_t incoming[] = {0, 1, 0x80000000u, UINT32_MAX};
    static const uint32_t flags[] = {0, 0xf80f0000u, 0x28050000u, 0x500a0000u};
    static const uint32_t assigned[] = {0, 1, 0x80000000u, UINT32_MAX};
    uint32_t cases = 0;
    for (uint32_t alignment = 0; alignment <= 4; alignment += 4)
    for (uint32_t id = 0; id < 5; id++)
    for (uint32_t value = 0; value < 4; value++)
    for (uint32_t flag = 0; flag < 4; flag++)
    for (uint32_t assign = 0; assign < 4; assign++) {
        uint32_t test_sp = 0x40510000u + alignment;
        volatile uint32_t *frame = (volatile uint32_t *)(uintptr_t)test_sp;
        volatile uint32_t *guard = (volatile uint32_t *)(uintptr_t)(test_sp - 1024u);
        Input input;
        Output output;
        for (uint32_t index = 0; index < 14; index++)
            input.registers[index] = 0x13700000u + index * 0x010101u;
        input.registers[13] = 0xacce5501u; /* LR is deliberately not a return PC. */
        input.apsr = flags[flag];
#if AHV_PARTITION_REPLAY_SETS_FLAGS
        input.registers[0] = incoming[value];
        input.registers[4] = assigned[assign];
        uint32_t changed_register = 0;
        uint32_t assigned_value = assigned[assign];
#else
        input.registers[8] = incoming[value];
        input.registers[4] = assigned[assign];
        uint32_t changed_register = 2;
        uint32_t assigned_value = incoming[value];
#endif
        for (uint32_t index = 0; index < 64; index++) {
            frame[index] = 0xa5a50000u + index;
            guard[index] = 0x5a5a0000u + index;
        }
        frame[AHV_PARTITION_ID_STACK_OFFSET / 4] = ids[id];
        partition_probe_invoke(&input, &output, test_sp);
        if (output.sp != test_sp || (output.apsr & 0xf80f0000u) !=
            expected_flags(input.apsr, assigned_value)) goto failed;
        for (uint32_t index = 0; index < 14; index++) {
            uint32_t wanted = index == changed_register ? assigned_value : input.registers[index];
            if (output.registers[index] != wanted) goto failed;
        }
        for (uint32_t index = 0; index < 64; index++) {
            uint32_t wanted = index == AHV_PARTITION_ID_STACK_OFFSET / 4 ?
                              ids[id] : 0xa5a50000u + index;
            /* Independent ABI contract: the writable argument is word five. */
            if (index == 5) wanted = ids[id] == 1 ? 0u : incoming[value];
            if (frame[index] != wanted || guard[index] != 0x5a5a0000u + index)
                goto failed;
        }
        cases++;
    }
    if (cases != 640 || ahv_partition_policy_stats.root.calls != 128 ||
        ahv_partition_policy_stats.data.calls != 128 ||
        ahv_partition_policy_stats.other.calls != 384 ||
        ahv_partition_policy_stats.root.resulting_writable != 0 ||
        ahv_partition_policy_stats.data.original_writable != UINT32_MAX ||
        ahv_partition_policy_stats.data.resulting_writable != UINT32_MAX ||
        ahv_partition_policy_stats.other.last_partition_id != UINT32_MAX)
        goto failed;
    ahv_partition_policy_stats.root.calls = UINT32_MAX;
    if (ahv_partition_policy_writable(1, 1) != 0 ||
        ahv_partition_policy_stats.root.calls != UINT32_MAX) goto failed;
    print("PARTITION_POLICY_640_CASES_PASS\n");
    print("PARTITION_POLICY_REGISTERS_LR_APSR_STACK_PASS\n");
    print("PARTITION_POLICY_BOTH_STACK_ALIGNMENTS_PASS\n");
    print("PARTITION_POLICY_DIAGNOSTICS_SATURATION_PASS\n");
    print("QEMU_TCG_ONLY_NO_APPLE_NO_DISK_NO_PHYSICAL_EXECUTION\n");
    return;
failed:
    print("PARTITION_POLICY_CPU_FAIL\n");
}
