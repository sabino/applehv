/* SPDX-License-Identifier: MIT */
#include "camera_kernel_jpeg.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t source[640 * 480 * 2], output[0x12c000 + 32];
int main(void)
{
    for (unsigned y = 0; y < 480; ++y)
        for (unsigned x = 0; x < 640; x += 2) {
            unsigned at = y * 1280 + x * 2;
            source[at] = (uint8_t)(16 + x * 219 / 640);
            source[at + 1] = 128;
            source[at + 2] = (uint8_t)(16 + (x + 1) * 219 / 640);
            source[at + 3] = 128;
        }
    AhvYuyvSurface s = {source,sizeof(source),640,480,1280};
    size_t used = 123;
    memset(output,0xa5,sizeof(output));
    assert(!ahv_camera_kernel_jpeg_encode(&s,AHV_JPEG_YUVS,output + 16,0x12c000,&used));
    assert(used > 400 && used < 0x12c000);
    assert(output[16] == 255 && output[17] == 0xd8);
    assert(output[16 + used - 2] == 255 && output[16 + used - 1] == 0xd9);
    for (unsigned n = 0; n < 16; ++n)
        assert(output[n] == 0xa5 && output[16 + 0x12c000 + n] == 0xa5);
    memset(output,0xa5,sizeof(output));
    assert(ahv_camera_kernel_jpeg_encode(&s,AHV_JPEG_YUVS,output + 16,500,&used) == AHV_JPEG_CAPACITY);
    assert(!used && output[516] == 0xa5);
    assert(ahv_camera_kernel_jpeg_encode(&s,AHV_JPEG_YUVS,source,sizeof(source),&used) == AHV_JPEG_ARGUMENT && !used);
    assert(ahv_camera_kernel_jpeg_encode(&s,0,output,sizeof(output),&used) == AHV_JPEG_ARGUMENT && !used);
    s.bytes = 1;
    assert(ahv_camera_kernel_jpeg_encode(&s,AHV_JPEG_YUVS,output,sizeof(output),&used) == AHV_JPEG_ARGUMENT && !used);
    s.bytes = sizeof(source); s.width = 639;
    assert(ahv_camera_kernel_jpeg_encode(&s,AHV_JPEG_YUVS,output,sizeof(output),&used) == AHV_JPEG_ARGUMENT && !used);
    s.width = 1602;
    assert(ahv_camera_kernel_jpeg_encode(&s,AHV_JPEG_YUVS,output,sizeof(output),&used) == AHV_JPEG_ARGUMENT && !used);
    puts("kernel JPEG bounds, failure length and independent buffer guards passed");
    return 0;
}
