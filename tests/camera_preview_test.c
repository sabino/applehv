/* SPDX-License-Identifier: MIT */
#include "camera_preview.h"
#include "camera_counter.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static int reference(double value)
{
    if(value<=0)return 0;
    if(value>=255)return 255;
    return (int)(value+0.5);
}
static int distance(int a,int b){return a>b?a-b:b-a;}
static void math(void)
{
    uint8_t input[4],output[8];AhvBgraSurface out={output,sizeof output,2,1,8};
    /* Independent floating-point matrix over all chroma values and several
     * luma extremes; both pixels share chroma but retain distinct luma. */
    const unsigned ys[]={0,1,16,64,128,235,254,255};
    for(unsigned u=0;u<256;++u)for(unsigned v=0;v<256;++v)
        for(unsigned k=0;k<sizeof ys/sizeof *ys;++k){
            input[0]=(uint8_t)u;input[2]=(uint8_t)v;
            input[1]=(uint8_t)ys[k];input[3]=(uint8_t)(255-ys[k]);
            assert(!ahv_uyvy_to_bgra(input,4,2,1,4,&out));
            for(unsigned n=0;n<2;++n){
                double y=input[1+n*2],cb=(int)u-128,cr=(int)v-128;
                assert(distance(output[n*4],reference(y+1.772*cb))<=1);
                assert(distance(output[n*4+1],reference(y-0.344136*cb-0.714136*cr))<=1);
                assert(distance(output[n*4+2],reference(y+1.402*cr))<=1);
                assert(output[n*4+3]==255);
            }
        }
    input[0]=input[2]=128;input[1]=0;input[3]=255;
    assert(!ahv_uyvy_to_bgra(input,4,2,1,4,&out));
    for(unsigned c=0;c<3;++c){assert(output[c]==0);assert(output[4+c]==255);}
}
static void bounds_and_restore(void)
{
    uint8_t in[24],image[48],panel[160],saved[16],before[160];
    memset(in,128,sizeof in);memset(image,0xa5,sizeof image);
    in[1]=20;in[3]=30;in[5]=40;in[7]=50;
    in[13]=60;in[15]=70;in[17]=80;in[19]=90;
    AhvBgraSurface converted={image,sizeof image,4,2,24};
    assert(!ahv_uyvy_to_bgra(in,sizeof in,4,2,12,&converted));
    assert(image[0]==20&&image[8]==40&&image[24]==60);
    for(unsigned row=0;row<2;++row)for(unsigned c=16;c<24;++c)assert(image[row*24+c]==0xa5);
    memset(panel,0x69,sizeof panel);memcpy(before,panel,sizeof panel);
    AhvBgraSurface scanout={panel,sizeof panel,6,5,32};
    assert(!ahv_bgra_region_save(&scanout,2,3,2,1,saved,sizeof saved));
    assert(!ahv_bgra_blit_half(&scanout,2,3,&converted));
    for(unsigned i=0;i<sizeof panel;++i){
        if(i>=3*32+8&&i<3*32+16)continue;
        assert(panel[i]==before[i]);
    }
    assert(panel[3*32+8]==20&&panel[3*32+12]==40);
    assert(!ahv_bgra_region_restore(&scanout,2,3,2,1,saved,sizeof saved));
    assert(!memcmp(panel,before,sizeof panel));
    assert(ahv_bgra_blit_half(&scanout,5,3,&converted)==-1);
    assert(ahv_bgra_region_save(&scanout,2,3,2,1,saved,7)==-1);
    assert(ahv_bgra_region_restore(&scanout,UINT32_MAX,3,2,1,saved,sizeof saved)==-1);
    assert(!memcmp(panel,before,sizeof panel));
    uint8_t image_before[48];memcpy(image_before,image,sizeof image);
    assert(ahv_uyvy_to_bgra(in,19,4,2,12,&converted)==-1);
    assert(ahv_uyvy_to_bgra(in,sizeof in,3,2,12,&converted)==-1);
    assert(ahv_uyvy_to_bgra(in,sizeof in,4,2,7,&converted)==-1);
    AhvBgraSurface small=converted;small.bytes=39;
    assert(ahv_uyvy_to_bgra(in,sizeof in,4,2,12,&small)==-1);
    small=converted;small.pixels=in;small.bytes=sizeof in;
    assert(ahv_uyvy_to_bgra(in,sizeof in,4,2,12,&small)==-1);
    small=converted;small.pixels=(volatile uint8_t *)(UINTPTR_MAX-15);
    assert(ahv_uyvy_to_bgra(in,sizeof in,4,2,12,&small)==-1);
    assert(!memcmp(image,image_before,sizeof image));
    assert(ahv_preview_crc32((const uint8_t *)"123456789",9)==0xcbf43926);
}
static void rotations(void)
{
    uint8_t source[]={128,10,128,20,128,30,128,40,128,50,128,60,128,70,128,80};
    uint8_t output[48];AhvBgraSurface out={output,sizeof output,2,4,12};
    const uint8_t expected[2][8]={{50,10,60,20,70,30,80,40},{40,80,30,70,20,60,10,50}};
    for(unsigned dir=0;dir<2;++dir){
        memset(output,0xa5,sizeof output);
        assert(!ahv_uyvy_to_bgra_rotated(source,sizeof source,4,2,8,&out,dir?3:1));
        for(unsigned y=0;y<4;++y){
            for(unsigned x=0;x<2;++x){
                for(unsigned c=0;c<3;++c)assert(output[y*12+x*4+c]==expected[dir][y*2+x]);
                assert(output[y*12+x*4+3]==255);
            }
            for(unsigned b=8;b<12;++b)assert(output[y*12+b]==0xa5);
        }
    }
    uint8_t before[48];memcpy(before,output,sizeof output);
    assert(ahv_uyvy_to_bgra_rotated(source,sizeof source,4,2,8,&out,2)==-1);
    assert(ahv_uyvy_to_bgra_rotated(source,15,4,2,8,&out,3)==-1);
    assert(!memcmp(before,output,sizeof output));
    out.width=1;out.height=2;out.stride=8;
    assert(!ahv_uyvy_to_bgra_rotated(source,sizeof source,4,2,8,&out,3));
    assert(output[0]==40&&output[8]==20);
    uint8_t panel[120];memset(panel,0x51,sizeof panel);
    AhvBgraSurface target={panel,sizeof panel,4,6,20};
    assert(!ahv_bgra_blit(&target,2,3,&out));assert(panel[3*20+8]==40&&panel[4*20+8]==20);
    assert(ahv_bgra_blit(&target,4,3,&out)==-1);
}
static void rotated_memory_layouts(void)
{
    /* Exercise the actual app dimensions, both rotations, aligned words,
     * unaligned pointers and odd row strides against an independent matrix. */
    static union { uint32_t alignment; uint8_t bytes[1284*480+16]; } input;
    static union { uint32_t alignment; uint8_t bytes[1220*400+16]; } output;
    for(unsigned layout=0;layout<4;++layout){
        unsigned source_stride=1280+(layout>=2),dest_stride=1216+(layout>=2);
        uint8_t *s=input.bytes+4+(layout&1u),*d=output.bytes+4+(layout>>1);
        memset(input.bytes,0x69,sizeof input.bytes);
        for(unsigned y=0;y<480;++y)for(unsigned x=0;x<1280;++x)
            s[y*source_stride+x]=(uint8_t)(x*37u+y*71u+(x*y>>3));
        uint32_t before=ahv_preview_crc32(input.bytes,sizeof input.bytes);
        AhvBgraSurface out={d,dest_stride*400u,304,400,dest_stride};
        for(unsigned turns=1;turns<=3;turns+=2){
            memset(output.bytes,0xa5,sizeof output.bytes);
            assert(!ahv_uyvy_to_bgra_rotated(s,source_stride*480u,640,480,
                                             source_stride,&out,turns));
            for(unsigned y=0;y<400;++y)for(unsigned x=0;x<304;++x){
                unsigned sx=turns==1 ? y*640/400 : 639-y*640/400;
                unsigned sy=turns==1 ? 479-x*480/304 : x*480/304;
                const uint8_t *pair=s+sy*source_stride+(sx/2)*4;
                double luma=pair[1+2*(sx%2)],u=(int)pair[0]-128,v=(int)pair[2]-128;
                const uint8_t *pixel=d+y*dest_stride+x*4;
                assert(distance(pixel[0],reference(luma+1.772*u))<=1);
                assert(distance(pixel[1],reference(luma-.344136*u-.714136*v))<=1);
                assert(distance(pixel[2],reference(luma+1.402*v))<=1);
                assert(pixel[3]==255);
            }
            for(unsigned y=0;y<400;++y)
                for(unsigned x=1216;x<dest_stride;++x)assert(d[y*dest_stride+x]==0xa5);
            for(unsigned n=0;n<(unsigned)(d-output.bytes);++n)assert(output.bytes[n]==0xa5);
            for(size_t n=(size_t)(d-output.bytes)+out.bytes;n<sizeof output.bytes;++n)
                assert(output.bytes[n]==0xa5);
            assert(ahv_preview_crc32(input.bytes,sizeof input.bytes)==before);
        }
    }
}
typedef struct { const uint64_t *values; unsigned count,index; } Reader;
static uint64_t raw(void *p){Reader *r=p;unsigned i=r->index++;return r->values[i<r->count?i:r->count-1];}
static void counter_tests(void)
{
    const uint64_t values[]={511,512,513,0,1023,1024,1025};Reader r={values,7,0};
    AhvCameraCounter s={0};assert(ahv_camera_stable_counter(raw,&r,&s)==513);
    assert(s.rejected==2&&r.index==3);
    assert(ahv_camera_stable_counter(raw,&r,&s)==1025&&s.rejected==5);
    const uint64_t invalid[]={512};r=(Reader){invalid,1,0};
    assert(ahv_camera_stable_counter(raw,&r,&s)==1025&&s.exhausted==1&&r.index==150);
    const uint64_t stationary[]={1025};r=(Reader){stationary,1,0};
    assert(ahv_camera_stable_counter(raw,&r,&s)==1025&&r.index==1);
}
int main(void){math();bounds_and_restore();rotations();rotated_memory_layouts();counter_tests();puts("CAMERA_PREVIEW_PASS");return 0;}
