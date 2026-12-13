/* SPDX-License-Identifier: MIT */
#include "gt917s_config.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

int main(void)
{
    uint8_t config[AHV_GT917S_CONFIG_BYTES] = {0};
    AhvGt917sConfig parsed;
    config[0] = 0x43;
    config[1] = 0xd0; config[2] = 0x02; /* 720 */
    config[3] = 0xa0; config[4] = 0x05; /* 1440 */
    config[5] = 10;
    config[6] = 0x0b; /* X2Y and high-level interrupt */
    config[238] = 1;
    uint16_t sum = 0;
    for (size_t i = 0; i < AHV_GT917S_CONFIG_DATA_BYTES; i += 2) {
        sum = (uint16_t)(sum + ((uint16_t)config[i] << 8) + config[i + 1]);
    }
    uint16_t checksum = (uint16_t)(0u - sum);
    config[236] = (uint8_t)(checksum >> 8);
    config[237] = (uint8_t)checksum;
    memset(&parsed, 0x5a, sizeof(parsed));
    assert(ahv_gt917s_parse_config(config, sizeof(config), &parsed));
    assert(parsed.checksum_ok && parsed.stored_checksum == checksum);
    assert(parsed.x_max == 720 && parsed.y_max == 1440);
    assert(parsed.version == 0x43 && parsed.max_contacts == 10);
    assert(parsed.switch1 & AHV_GT917S_CONFIG_X2Y);
    assert(parsed.fresh == 1);

    config[6] ^= AHV_GT917S_CONFIG_X2Y;
    assert(ahv_gt917s_parse_config(config, sizeof(config), &parsed));
    assert(!parsed.checksum_ok);
    assert(!(parsed.switch1 & AHV_GT917S_CONFIG_X2Y));
    assert(parsed.calculated_checksum != parsed.stored_checksum);
    memset(&parsed, 0x5a, sizeof(parsed));
    assert(!ahv_gt917s_parse_config(config, sizeof(config) - 1, &parsed));
    assert(parsed.version == 0x5a);
    assert(!ahv_gt917s_parse_config(NULL, sizeof(config), &parsed));
    assert(!ahv_gt917s_parse_config(config, sizeof(config), NULL));
    return 0;
}
