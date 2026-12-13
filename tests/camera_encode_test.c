/* SPDX-License-Identifier: MIT */
#include "camera_encode.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static unsigned locked, unlocks, allocated, freed, released, encoded;
static int fail_alloc, fail_finalize, fail_unlock;
static uint32_t width = 640, format = 0x79757673;
static uint8_t source[640 * 480 * 2];
static const uint8_t jpeg[] = {0xff, 0xd8, 0x01, 0xff, 0xd9};
static void *pixel_info;
static const void *pixel_data;
static void (*pixel_release)(void *, const void *, size_t);
enum { RGB = 1, PROVIDER, IMAGE, DATA, TYPE, DESTINATION };
#define OBJECT(n) ((void *)(uintptr_t)(n))
static int32_t lock_surface(void *s, uint32_t flags, void *seed)
{ assert(s == source && flags == 1 && !seed && !locked); locked = 1; return 0; }
static int32_t unlock_surface(void *s, uint32_t flags, void *seed)
{ assert(s == source && flags == 1 && !seed && locked); locked = 0; ++unlocks; return fail_unlock; }
static uint32_t get_width(void *s) { assert(s == source); return width; }
static uint32_t get_height(void *s) { assert(s == source); return 480; }
static uint32_t get_stride(void *s) { assert(s == source); return 1280; }
static uint32_t get_bytes(void *s) { assert(s == source); return sizeof(source); }
static uint32_t get_format(void *s) { assert(s == source); return format; }
static void *get_address(void *s) { assert(s == source && locked); return s; }
static void *allocate(size_t n) { assert(n == 640 * 480 * 4); if(fail_alloc) return 0; ++allocated; return malloc(n); }
static void free_pixels(void *p) { ++freed; free(p); }
static void *rgb(void) { assert(!locked); return OBJECT(RGB); }
static void rgb_release(void *p) { assert(p == OBJECT(RGB)); }
static void *provider(void *info, const void *p, size_t n,
                      void (*release)(void *, const void *, size_t))
{ assert(n == 640 * 480 * 4 && ((const uint8_t *)p)[3] == 255); pixel_info=info;pixel_data=p;pixel_release=release;return OBJECT(PROVIDER); }
static void provider_release(void *p)
{ assert(p == OBJECT(PROVIDER));pixel_release(pixel_info,pixel_data,640*480*4);pixel_release=0; }
static void *image(size_t w,size_t h,size_t bpc,size_t bpp,size_t stride,
                   void *space,uint32_t flags,void *p,const float *decode,int interp,int intent)
{ assert(w==640 && h==480 && bpc==8 && bpp==32 && stride==2560 && space==OBJECT(RGB));assert(flags==0x2006 && p==OBJECT(PROVIDER) && !decode && !interp && !intent);return OBJECT(IMAGE); }
static void image_release(void *p) { assert(p == OBJECT(IMAGE)); }
static void *data(void *allocator,int32_t capacity) { assert(!allocator && !capacity); return OBJECT(DATA); }
static int32_t data_length(void *p) { assert(p == OBJECT(DATA)); return sizeof(jpeg); }
static const uint8_t *data_address(void *p) { assert(p == OBJECT(DATA));return jpeg; }
static void *string(void *allocator,const char *text,uint32_t encoding)
{ assert(!allocator && !strcmp(text,"public.jpeg") && encoding==0x08000100);return OBJECT(TYPE); }
static void release(void *p) { assert(p==OBJECT(DATA) || p==OBJECT(TYPE) || p==OBJECT(DESTINATION));++released; }
static void *destination(void *d,void *type,size_t count,void *options)
{ assert(d==OBJECT(DATA) && type==OBJECT(TYPE) && count==1 && !options);return OBJECT(DESTINATION); }
static void add_image(void *d,void *i,void *options)
{ assert(d==OBJECT(DESTINATION) && i==OBJECT(IMAGE) && !options && !locked);++encoded; }
static int finalize(void *d) { assert(d==OBJECT(DESTINATION));return !fail_finalize; }
int main(void)
{
    AhvCameraEncodeAPI api={lock_surface,unlock_surface,get_width,get_height,
        get_stride,get_bytes,get_format,get_address,allocate,free_pixels,rgb,rgb_release,
        provider,provider_release,image,image_release,data,data_length,data_address,
        string,release,destination,add_image,finalize};
    for(size_t i=0;i<sizeof(source);i+=4) {
        source[i]=64;source[i+1]=128;source[i+2]=192;source[i+3]=128;
    }
    void *out=OBJECT(99);
    assert(ahv_camera_encode_jpeg(&api,source,&out)==1 && out==OBJECT(DATA));
    assert(!locked && unlocks==1 && allocated==1 && freed==1 && released==2 && encoded==1);
    fail_alloc=1;out=OBJECT(99);
    assert(!ahv_camera_encode_jpeg(&api,source,&out) && !out && unlocks==2 && freed==1);
    fail_alloc=0;fail_finalize=1;
    assert(!ahv_camera_encode_jpeg(&api,source,&out) && !out && unlocks==3 && allocated==2 && freed==2 && released==5);
    fail_finalize=0;fail_unlock=1;
    assert(!ahv_camera_encode_jpeg(&api,source,&out) && !out && unlocks==4 && allocated==3 && freed==3 && encoded==2);
    fail_unlock=0;width=1600;
    assert(!ahv_camera_encode_jpeg(&api,source,&out) && !out && unlocks==4);
    width=640;format=0x42475241;
    assert(!ahv_camera_encode_jpeg(&api,source,&out) && !out && unlocks==4);
    assert(!ahv_camera_encode_jpeg(0,source,&out) && !out);
    return 0;
}
