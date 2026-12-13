/* SPDX-License-Identifier: MIT */
#include "camera_kernel_jpeg_bridge.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t pixels[16*8*2], jpeg[4096];
typedef struct {
    unsigned acquired, held, released, finished, produced;
    int fail_acquire, fail_finish, alias, bad_size;
} Fixture;
static int32_t acquire(void *context, uint32_t id, int writing, AhvKernelJpegSurface *s)
{
    Fixture *f = context; ++f->acquired;
    assert(id == (writing ? 2u : 1u));
    if (f->fail_acquire == (int)id) return AHV_CAMERA_BRIDGE_IO_ERROR;
    ++f->held;
    *s = (AhvKernelJpegSurface){
        .data = {writing ? jpeg : pixels,writing ? sizeof(jpeg) : sizeof(pixels),16,8,32},
        .format = writing ? 0x4a504547 : AHV_JPEG_YUVS,
        .surface = id, .descriptor = id+10, .mapping = id+20
    };
    if (f->alias && writing) s->descriptor = 11;
    if (f->bad_size && !writing) --s->data.bytes;
    return 0;
}
static int32_t finish(void *context, AhvKernelJpegSurface *s, int produced)
{
    Fixture *f = context; assert(f->held); ++f->finished;
    if (produced) { assert(s->surface == 2); ++f->produced; }
    return f->fail_finish == (int)s->surface ? AHV_CAMERA_BRIDGE_IO_ERROR : 0;
}
static void release(void *context, AhvKernelJpegSurface *s)
{
    Fixture *f = context; assert(f->held && s->surface); --f->held; ++f->released;
}
int main(void)
{
    memset(pixels,128,sizeof(pixels));
    uint32_t input[10] = {0,1,sizeof(pixels),0,2,sizeof(jpeg),0xdeadbeef,16,8,5}, output[10];
    Fixture f = {0}; AhvKernelJpegIO io = {&f,acquire,finish,release};
    assert(!ahv_camera_kernel_jpeg_request(&io,input,40,output,40));
    assert(output[6] > 400 && output[6] <= sizeof(jpeg) && input[6] == 0xdeadbeef);
    assert(f.acquired == 2 && f.finished == 2 && f.released == 2 && !f.held && f.produced == 1);
    for (int id = 1; id <= 2; ++id) {
        f = (Fixture){.fail_acquire = id};
        assert(ahv_camera_kernel_jpeg_request(&io,input,40,output,40) == AHV_CAMERA_BRIDGE_IO_ERROR);
        assert(!output[6] && !f.held && f.released == (unsigned)id-1);
        f = (Fixture){.fail_finish = id};
        assert(ahv_camera_kernel_jpeg_request(&io,input,40,output,40) == AHV_CAMERA_BRIDGE_IO_ERROR);
        assert(!output[6] && !f.held && f.finished == 2 && f.released == 2);
    }
    f = (Fixture){.alias = 1};
    assert(ahv_camera_kernel_jpeg_request(&io,input,40,output,40) == AHV_CAMERA_BRIDGE_ARGUMENT);
    assert(!output[6] && !f.held && !f.produced && f.released == 2);
    f = (Fixture){.bad_size = 1};
    assert(ahv_camera_kernel_jpeg_request(&io,input,40,output,40) == AHV_CAMERA_BRIDGE_ARGUMENT);
    assert(!output[6] && !f.held && f.released == 1);
    f = (Fixture){0}; input[3] = 1;
    assert(ahv_camera_kernel_jpeg_request(&io,input,40,output,40) == AHV_CAMERA_BRIDGE_ARGUMENT);
    assert(!output[6] && !f.acquired);
    puts("stock JPEG request, exact lengths, surface ownership and error cleanup passed");
    return 0;
}
