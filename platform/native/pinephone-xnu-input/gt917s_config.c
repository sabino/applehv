/* SPDX-License-Identifier: MIT */
#include "gt917s_config.h"

int ahv_gt917s_parse_config(const uint8_t *bytes, size_t length,
                            AhvGt917sConfig *out)
{
    if (!bytes || !out || length != AHV_GT917S_CONFIG_BYTES) {
        return 0;
    }
    uint16_t sum = 0;
    for (size_t i = 0; i < AHV_GT917S_CONFIG_DATA_BYTES; i += 2) {
        sum = (uint16_t)(sum + ((uint16_t)bytes[i] << 8) + bytes[i + 1]);
    }
    AhvGt917sConfig parsed = {0};
    parsed.version = bytes[0];
    parsed.x_max = (uint16_t)(bytes[1] | ((uint16_t)bytes[2] << 8));
    parsed.y_max = (uint16_t)(bytes[3] | ((uint16_t)bytes[4] << 8));
    parsed.max_contacts = bytes[5] & 0x0fu;
    parsed.switch1 = bytes[AHV_GT917S_CONFIG_SWITCH1];
    parsed.stored_checksum =
        (uint16_t)(((uint16_t)bytes[236] << 8) | bytes[237]);
    parsed.calculated_checksum = (uint16_t)(0u - sum);
    parsed.checksum_ok = parsed.calculated_checksum == parsed.stored_checksum;
    parsed.fresh = bytes[238];
    *out = parsed;
    return 1;
}
