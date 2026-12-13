/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stddef.h>
#include "mmc_transport.h"

int main(void)
{
    /* CSD-v1 RESP0..3 examples following the pinned QEMU SD card model. */
    uint32_t response[4] = {0x92400001u, 0xffcfc000u, 0x5f59e03fu, 0x00260032u};
    /* C_SIZE=255, C_SIZE_MULT=7, READ_BL_LEN=9: 64 MiB. */
    assert(a64_mmc_sdsc_blocks(response) == 131072u);
    response[2] = 0x5f59e1ffu; /* C_SIZE=2047: 512 MiB. */
    assert(a64_mmc_sdsc_blocks(response) == 1048576u);
    response[2] = 0x5f59e3ffu; /* C_SIZE=4095: 1 GiB. */
    assert(a64_mmc_sdsc_blocks(response) == 2097152u);
    response[2] = 0x5f5ae3ffu; /* 2 GiB is outside the diagnostic limit. */
    assert(a64_mmc_sdsc_blocks(response) == 0);
    response[2] = 0x5f58e03fu; /* Unsupported block length below 512. */
    assert(a64_mmc_sdsc_blocks(response) == 0);
    response[2] = 0x5f5fe03fu; /* Reserved block length. */
    assert(a64_mmc_sdsc_blocks(response) == 0);
    response[2] = 0x5f59e03fu;
    response[3] = 0x40260032u; /* SDHC CSD-v2 is not byte-addressed. */
    assert(a64_mmc_sdsc_blocks(response) == 0);
    assert(a64_mmc_sdsc_blocks(NULL) == 0);
    return 0;
}
