/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_GT917S_CONFIG_H
#define APPLEHV_GT917S_CONFIG_H

#include <stddef.h>
#include <stdint.h>

enum {
    AHV_GT917S_CONFIG_BASE = 0x8050,
    AHV_GT917S_CONFIG_DATA_BYTES = 236,
    AHV_GT917S_CONFIG_BYTES = 239,
    AHV_GT917S_CONFIG_SWITCH1 = 6,
    AHV_GT917S_CONFIG_X2Y = 8,
};

typedef struct {
    uint16_t x_max;
    uint16_t y_max;
    uint16_t stored_checksum;
    uint16_t calculated_checksum;
    uint8_t version;
    uint8_t max_contacts;
    uint8_t switch1;
    uint8_t fresh;
    uint8_t checksum_ok;
} AhvGt917sConfig;

/* GT917S's 0x8050..0x813e config has 236 data bytes, a big-endian 16-bit
 * two's-complement checksum at 0x813c, and Config_Fresh at 0x813e. This is
 * distinct from the GT911's 0x8047, 8-bit checksum layout. */
int ahv_gt917s_parse_config(const uint8_t *bytes, size_t length,
                            AhvGt917sConfig *out);

#endif
