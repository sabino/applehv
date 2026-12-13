/* SPDX-License-Identifier: MIT */
#include "camera_thumbnail.h"
#include "camera_preview.h"
int ahv_camera_thumbnail(const volatile uint8_t *frame,size_t bytes,
                           void (*print)(const char *,...))
{
    if(!frame || bytes!=640*480*2 || !print)return -1;
    const char *hex="0123456789abcdef";
    print("AppleHV camera thumbnail: begin width=64 height=48 format=RGB step=10\n");
    for(unsigned y=0;y<48;++y){
        char row[64*6+1];
        for(unsigned x=0;x<64;++x){
            /* Each selected x is even, retaining that real pixel's chroma
             * pair. Convert both pixels locally and emit the selected one. */
            const volatile uint8_t *p=frame+y*10*1280+x*10*2;
            uint8_t source[4],bgra[8];
            for(unsigned b=0;b<4;++b)source[b]=p[b];
            AhvBgraSurface out={bgra,sizeof bgra,2,1,8};
            if(ahv_uyvy_to_bgra(source,sizeof source,2,1,4,&out))return -1;
            for(unsigned c=0;c<3;++c){
                unsigned value=bgra[2-c];row[x*6+c*2]=hex[value>>4];row[x*6+c*2+1]=hex[value&15];
            }
        }
        row[64*6]=0;print("AppleHV camera thumbnail row: y=%u rgb=%s\n",y,row);
    }
    print("AppleHV camera thumbnail: end\n");return 0;
}
