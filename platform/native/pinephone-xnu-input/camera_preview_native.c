/* SPDX-License-Identifier: MIT */
#include "camera_preview_native.h"
#include "camera_preview.h"
/* All addresses are reviewed reservations from the native board layout.
 * The panel rectangle is below the centered guest image, which ends at 1200. */
enum { PANEL_BYTES=0x3f5000, GUEST_BYTES=0x96000, RESERVE_BYTES=0x200000,
       FRAME_OFFSET=0x1000, FRAME_BYTES=180*240*4,
       BACKUP_OFFSET=0x140000, BACKUP_BYTES=180*240*4,
       ROI_X=270, ROI_Y=1200, ROI_WIDTH=180, ROI_HEIGHT=240 };
extern const uint32_t ahv_preview_rotation_turns;
static AhvPreviewBindings bindings;
static uint64_t first_present,last_present;
static volatile uint8_t *reservation, *guest;
static AhvBgraSurface panel, converted;
static uint32_t frames, initialized, backup_crc, guest_before, scanout_before;
static uintptr_t mapped(uintptr_t pa,uint32_t bytes)
{
    uintptr_t va=bindings.map_io(pa,bytes);
    return va && bindings.map_device(va,pa,pa+bytes,3)==va+bytes ? va : 0;
}
static int cache_geometry(void)
{
    uint32_t midr,ctr;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 0" : "=r"(midr));
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 1" : "=r"(ctr));
    return ((midr>>4)&0xfffu)==0xd03u && ((ctr>>16)&15u)==4u;
}
static void synchronize_roi(void)
{
    /* Device descriptors avoid a cached CPU alias. Clean by VA to PoC and
     * barrier also give the DE reader an explicit completed-write boundary. */
    __asm__ volatile("dsb sy" ::: "memory");
    for (unsigned y=ROI_Y;y<ROI_Y+ROI_HEIGHT;++y) {
        uintptr_t first=(uintptr_t)panel.pixels+y*panel.stride+ROI_X*4u;
        uintptr_t end=first+ROI_WIDTH*4u;
        for (uintptr_t line=first&~(uintptr_t)63;line<end;line+=64)
            __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(line) : "memory");
    }
    __asm__ volatile("dsb sy" ::: "memory");
}
static int guards(void)
{
    const unsigned offsets[]={0,FRAME_OFFSET+FRAME_BYTES,BACKUP_OFFSET-4096,
                               BACKUP_OFFSET+BACKUP_BYTES};
    for(unsigned n=0;n<4;++n)
        for(unsigned byte=0;byte<4096;++byte)
            if(reservation[offsets[n]+byte]!=0xa5)return 0;
    return 1;
}
void ahv_preview_native_configure(const AhvPreviewBindings *b)
{
    bindings.map_io=b->map_io;bindings.map_device=b->map_device;bindings.print=b->print;bindings.counter=b->counter;
    first_present=last_present=0;
    reservation=guest=0;panel.pixels=converted.pixels=0;
    frames=initialized=backup_crc=guest_before=scanout_before=0;
}
static int begin(void)
{
    if(!bindings.map_io || !bindings.map_device || !bindings.print || !cache_geometry())return -1;
    reservation=(volatile uint8_t *)mapped(0x59100000,RESERVE_BYTES);
    panel=(AhvBgraSurface){(volatile uint8_t *)mapped(0x47c00000,PANEL_BYTES),
                           PANEL_BYTES,720,1440,2880};
    guest=(volatile uint8_t *)mapped(0x57f00000,GUEST_BYTES);
    if(!reservation || !panel.pixels || !guest)return -1;
    for(unsigned n=0;n<RESERVE_BYTES;++n)reservation[n]=0xa5;
    converted=(AhvBgraSurface){reservation+FRAME_OFFSET,FRAME_BYTES,180,240,720};
    guest_before=ahv_preview_crc32(guest,GUEST_BYTES);
    scanout_before=ahv_preview_crc32(panel.pixels,PANEL_BYTES);
    if(ahv_bgra_region_save(&panel,ROI_X,ROI_Y,ROI_WIDTH,ROI_HEIGHT,
                            reservation+BACKUP_OFFSET,BACKUP_BYTES))return -1;
    backup_crc=ahv_preview_crc32(reservation+BACKUP_OFFSET,BACKUP_BYTES);
    initialized=1;
    bindings.print("AppleHV camera preview: begin scanout=47c00000 guest=57f00000 "
                   "scratch=59100000..59300000 roi=270,1200,180,240 rotation=%u "
                   "format=BGRA matrix=601-full guest_crc=%08x scanout_crc=%08x backup_crc=%08x\n",
                   ahv_preview_rotation_turns*90u,guest_before,scanout_before,backup_crc);
    return 0;
}
static void thumbnail(void)
{
    static const char digits[]="0123456789abcdef";
    /* Sample the final upright viewfinder at 2:1. Small CRC-framed chunks
     * are repeated so independent UART text can neither corrupt a PNG nor
     * silently replace missing pixels. The sensor is already in standby. */
    bindings.print("AppleHV camera thumbnail: begin width=90 height=120 format=RGB step=2 frame=%u\n",frames);
    for(unsigned y=0;y<120;++y)
        for(unsigned chunk=0;chunk<3;++chunk){
            char text[181];uint8_t rgb[90];
            for(unsigned x=0;x<30;++x){
                const volatile uint8_t *p=converted.pixels+y*2*converted.stride+(chunk*30+x)*2*4;
                for(unsigned c=0;c<3;++c){
                    unsigned value=p[2-c];rgb[x*3+c]=(uint8_t)value;
                    text[x*6+c*2]=digits[value>>4];text[x*6+c*2+1]=digits[value&15];
                }
            }
            text[180]=0;uint32_t crc=ahv_preview_crc32(rgb,sizeof rgb);
            for(unsigned copy=0;copy<2;++copy)
                bindings.print("AHVCAMRGB y=%u x=%u crc=%08x rgb=%s\n",y,chunk*30,crc,text);
        }
    bindings.print("AppleHV camera thumbnail: end frame=%u\n",frames);
}
int ahv_preview_native_present(const volatile uint8_t *frame,size_t bytes)
{
    if(!initialized && begin())return -1;
    if(!guards() || (frames%32u==0 && ahv_preview_crc32(reservation+BACKUP_OFFSET,BACKUP_BYTES)!=backup_crc))return -1;
    if(ahv_uyvy_to_bgra_rotated(frame,bytes,640,480,1280,&converted,ahv_preview_rotation_turns) ||
       !guards() || ahv_bgra_blit(&panel,ROI_X,ROI_Y,&converted))return -1;
    synchronize_roi();++frames;
    last_present=bindings.counter(0);if(frames==1)first_present=last_present;
    if(frames==1 || frames%32u==0)
        bindings.print("AppleHV camera preview: frame=%u bgra_crc=%08x guards=1\n",
                       frames,ahv_preview_crc32(converted.pixels,FRAME_BYTES));
    return 0;
}
int ahv_preview_native_end(void)
{
    if(!initialized){
        if(bindings.print)bindings.print("AppleHV camera preview restore: initialized=0 frames=0\n");
        return 0;
    }
    int guard_ok=guards();
    int backup_ok=ahv_preview_crc32(reservation+BACKUP_OFFSET,BACKUP_BYTES)==backup_crc;
    int rc=backup_ok ? ahv_bgra_region_restore(&panel,ROI_X,ROI_Y,ROI_WIDTH,ROI_HEIGHT,
                                              reservation+BACKUP_OFFSET,BACKUP_BYTES) : -1;
    if(!rc)synchronize_roi();
    uint32_t scanout_after=ahv_preview_crc32(panel.pixels,PANEL_BYTES);
    uint32_t guest_after=ahv_preview_crc32(guest,GUEST_BYTES);
    int roi_ok=!rc;
    for(unsigned row=0;roi_ok && row<ROI_HEIGHT;++row)
        for(unsigned col=0;col<ROI_WIDTH*4;++col)
            if(panel.pixels[(ROI_Y+row)*panel.stride+ROI_X*4u+col] !=
               reservation[BACKUP_OFFSET+row*ROI_WIDTH*4u+col]){roi_ok=0;break;}
    bindings.print("AppleHV camera preview restore: initialized=1 frames=%u "
                   "roi=%u guards=%u backup=%u guest_unchanged=%u "
                   "scanout_unchanged=%u guest_before=%08x guest_after=%08x "
                   "scanout_before=%08x scanout_after=%08x\n",frames,roi_ok,
                   guard_ok,backup_ok,guest_before==guest_after,scanout_before==scanout_after,
                   guest_before,guest_after,scanout_before,scanout_after);
    bindings.print("AppleHV camera preview timing: frames=%u present_ticks=%u hz=24000000\n",
                   frames,(uint32_t)(last_present-first_present));
    if(roi_ok && guard_ok && backup_ok && frames)thumbnail();
    initialized=0;
    return roi_ok && guard_ok && backup_ok && guest_before==guest_after ? 0 : -1;
}
