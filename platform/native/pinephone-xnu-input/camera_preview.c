/* SPDX-License-Identifier: MIT */
#include "camera_preview.h"
#include "camera_crc32.h"
/* Aligned RAM mapped as Device memory still supports word accesses. Avoid
 * seven separate bus transactions per rotated pixel when both surfaces permit
 * one UYVY-pair read and one BGRA write. Byte access remains the fallback. */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
typedef uint32_t PixelWord __attribute__((__may_alias__));
#define AHV_PIXEL_WORDS 1
#else
#define AHV_PIXEL_WORDS 0
#endif
static int extent(const volatile uint8_t *p, size_t bytes, uint32_t width,
                  uint32_t height, uint32_t stride, uint32_t bpp)
{
    if (!p || !width || !height || width > 720 || height > 1440 ||
        stride < width*bpp || (uint64_t)(height-1)*stride+width*bpp > bytes ||
        (uintptr_t)p > UINTPTR_MAX-bytes) return 0;
    return 1;
}
static int surface(const AhvBgraSurface *s)
{
    return s && extent(s->pixels,s->bytes,s->width,s->height,s->stride,4);
}
static int separate(const volatile uint8_t *a, size_t na,
                    const volatile uint8_t *b, size_t nb)
{
    return (uintptr_t)a+na <= (uintptr_t)b || (uintptr_t)b+nb <= (uintptr_t)a;
}
static uint8_t channel(int q8)
{
    if (q8 <= 0) return 0;
    if (q8 >= 255*256) return 255;
    return (uint8_t)((q8+128)/256);
}
int ahv_uyvy_to_bgra(const volatile uint8_t *source, size_t bytes,
                      uint32_t width, uint32_t height, uint32_t stride,
                      const AhvBgraSurface *out)
{
    if ((width&1u) || width>640 || height>480 ||
        !extent(source,bytes,width,height,stride,2) || !surface(out) ||
        out->width!=width || out->height!=height ||
        !separate(source,bytes,out->pixels,out->bytes)) return -1;
    for (uint32_t y=0; y<height; ++y) {
        const volatile uint8_t *s=source+(size_t)y*stride;
        volatile uint8_t *d=out->pixels+(size_t)y*out->stride;
        for (uint32_t x=0; x<width; x+=2) {
            int u=(int)s[0]-128, v=(int)s[2]-128;
            for (unsigned n=0; n<2; ++n) {
                int luma=(int)s[1+n*2]*256;
                d[n*4]=channel(luma+454*u);
                d[n*4+1]=channel(luma-88*u-183*v);
                d[n*4+2]=channel(luma+359*v);
                d[n*4+3]=255;
            }
            s+=4;d+=8;
        }
    }
    return 0;
}
int ahv_uyvy_to_bgra_rotated(const volatile uint8_t *source,size_t bytes,
                              uint32_t width,uint32_t height,uint32_t stride,
                              const AhvBgraSurface *out,unsigned turns)
{
    if((turns!=1&&turns!=3) || (width&1u) || width>640 || height>480 ||
       !extent(source,bytes,width,height,stride,2) || !surface(out) ||
       out->width>height || out->height>width ||
       !separate(source,bytes,out->pixels,out->bytes))return -1;
#if AHV_PIXEL_WORDS
    int words=(((uintptr_t)source|(uintptr_t)out->pixels|stride|out->stride)&3u)==0;
#endif
    for(uint32_t y=0;y<out->height;++y){
        uint32_t across=y*width/out->height;
        uint32_t sx=turns==1 ? across : width-1-across;
        volatile uint8_t *d=out->pixels+(size_t)y*out->stride;
        for(uint32_t x=0;x<out->width;++x){
            uint32_t down=x*height/out->width;
            uint32_t sy=turns==1 ? height-1-down : down;
            const volatile uint8_t *s=source+(size_t)sy*stride+(sx&~1u)*2u;
            int u,v,luma;
#if AHV_PIXEL_WORDS
            if(words){
                uint32_t pair=*(const volatile PixelWord *)(const volatile void *)s;
                u=(int)(pair&255u)-128;v=(int)((pair>>16)&255u)-128;
                luma=(int)((pair>>((sx&1u)?24:8))&255u)*256;
                uint32_t pixel=(uint32_t)channel(luma+454*u)|
                    (uint32_t)channel(luma-88*u-183*v)<<8|
                    (uint32_t)channel(luma+359*v)<<16|0xff000000u;
                *(volatile PixelWord *)(volatile void *)(d+x*4u)=pixel;
                continue;
            }
#endif
            u=(int)s[0]-128;v=(int)s[2]-128;luma=(int)s[(sx&1u)?3:1]*256;
            d[x*4]=channel(luma+454*u);d[x*4+1]=channel(luma-88*u-183*v);
            d[x*4+2]=channel(luma+359*v);d[x*4+3]=255;
        }
    }
    return 0;
}
static int region(const AhvBgraSurface *s,uint32_t x,uint32_t y,
                  uint32_t width,uint32_t height)
{
    return surface(s) && width && height && x<s->width && y<s->height &&
           width<=s->width-x && height<=s->height-y;
}
int ahv_bgra_blit(const AhvBgraSurface *out,uint32_t x,uint32_t y,
                    const AhvBgraSurface *in)
{
    if(!surface(in) || !region(out,x,y,in->width,in->height) ||
       !separate(in->pixels,in->bytes,out->pixels,out->bytes))return -1;
    for(uint32_t row=0;row<in->height;++row)
        for(uint32_t col=0;col<in->width*4;++col)
            out->pixels[(size_t)(row+y)*out->stride+x*4u+col]=in->pixels[(size_t)row*in->stride+col];
    return 0;
}
int ahv_bgra_blit_half(const AhvBgraSurface *out,uint32_t x,uint32_t y,
                        const AhvBgraSurface *in)
{
    if (!surface(in) || (in->width&1u) || (in->height&1u) ||
        !region(out,x,y,in->width/2,in->height/2) ||
        !separate(in->pixels,in->bytes,out->pixels,out->bytes)) return -1;
    for (uint32_t row=0;row<in->height/2;++row) {
        const volatile uint8_t *s=in->pixels+(size_t)row*2*in->stride;
        volatile uint8_t *d=out->pixels+(size_t)(row+y)*out->stride+x*4u;
        for (uint32_t col=0;col<in->width/2;++col)
            for (unsigned b=0;b<4;++b) d[col*4+b]=s[col*8+b];
    }
    return 0;
}
static int backup_ok(const AhvBgraSurface *s,uint32_t x,uint32_t y,
                     uint32_t w,uint32_t h,const volatile uint8_t *b,size_t bytes)
{
    return region(s,x,y,w,h) && b && (uint64_t)w*h*4<=bytes &&
           (uintptr_t)b<=UINTPTR_MAX-bytes && separate(s->pixels,s->bytes,b,bytes);
}
int ahv_bgra_region_save(const AhvBgraSurface *s,uint32_t x,uint32_t y,
                           uint32_t w,uint32_t h,volatile uint8_t *b,size_t bytes)
{
    if (!backup_ok(s,x,y,w,h,b,bytes)) return -1;
    for (uint32_t row=0;row<h;++row)
        for (uint32_t col=0;col<w*4;++col)
            b[(size_t)row*w*4+col]=s->pixels[(size_t)(y+row)*s->stride+x*4u+col];
    return 0;
}
int ahv_bgra_region_restore(const AhvBgraSurface *s,uint32_t x,uint32_t y,
                              uint32_t w,uint32_t h,
                              const volatile uint8_t *b,size_t bytes)
{
    if (!backup_ok(s,x,y,w,h,b,bytes)) return -1;
    for (uint32_t row=0;row<h;++row)
        for (uint32_t col=0;col<w*4;++col)
            s->pixels[(size_t)(y+row)*s->stride+x*4u+col]=b[(size_t)row*w*4+col];
    return 0;
}
uint32_t ahv_preview_crc32(const volatile uint8_t *p,size_t bytes)
{
    uint32_t crc=~0u;
    while (bytes--) {
        crc=ahv_camera_crc_byte(crc,*p++);
    }
    return ~crc;
}
