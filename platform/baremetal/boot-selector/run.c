/* SPDX-License-Identifier: MIT */
#include "run.h"
int ahv_menu_copy_damage(uint32_t *front,size_t front_capacity,
                         const uint32_t *back,size_t back_capacity,
                         size_t stride,const AhvMenuDamage *damage)
{
    if(!front || !back || !damage || !damage->count || damage->count>3 ||
       stride<AHV_MENU_WIDTH || stride>SIZE_MAX/AHV_MENU_HEIGHT/sizeof(uint32_t) ||
       front_capacity<stride*AHV_MENU_HEIGHT || back_capacity<stride*AHV_MENU_HEIGHT)
        return 0;
    uintptr_t f=(uintptr_t)front,b=(uintptr_t)back;
    size_t bytes=stride*AHV_MENU_HEIGHT*sizeof(uint32_t);
    if(f>UINTPTR_MAX-bytes || b>UINTPTR_MAX-bytes ||
       (f<b+bytes && b<f+bytes)) return 0;
    for(unsigned n=0;n<damage->count;++n) {
        const AhvMenuRect *r=&damage->rects[n];
        if(r->x>=AHV_MENU_WIDTH || r->y>=AHV_MENU_HEIGHT || !r->width || !r->height ||
           r->width>AHV_MENU_WIDTH-r->x || r->height>AHV_MENU_HEIGHT-r->y) return 0;
    }
    for(unsigned n=0;n<damage->count;++n) {
        const AhvMenuRect *r=&damage->rects[n];
        for(unsigned y=r->y;y<r->y+r->height;++y)
            for(unsigned x=r->x;x<r->x+r->width;++x) front[y*stride+x]=back[y*stride+x];
    }
    return 1;
}
uint32_t ahv_menu_run(const AhvMenuEntry *entries, size_t count,
                      const AhvMenuBackend *b)
{
    if (!b || !b->now_ms || !b->poll_event || !b->publish || !b->wait_ms) return 0;
    AhvMenu menu;
    AhvMenuDamage damage={.rects={{0,0,AHV_MENU_WIDTH,AHV_MENU_HEIGHT}},.count=1};
    if (!ahv_menu_init(&menu,entries,count,b->now_ms(b->context)) ||
        !ahv_menu_render(&menu,b->pixels,b->capacity_words,b->stride_words) ||
        !b->publish(b->context,&damage)) return 0;
    menu.started_ms = menu.last_ms = b->now_ms(b->context);
    for (;;) {
        AhvMenuEvent event = b->poll_event(b->context);
        if (event < AHV_MENU_TICK || event > AHV_MENU_INTERACT) return 0;
        AhvMenu previous=menu;
        (void)ahv_menu_update(&menu,event,b->now_ms(b->context));
        damage.count=0;
        if(previous.selected!=menu.selected) {
            damage.rects[damage.count++]=(AhvMenuRect){0,312+(unsigned)previous.selected*180,
                                                     AHV_MENU_WIDTH,155};
            damage.rects[damage.count++]=(AhvMenuRect){0,312+(unsigned)menu.selected*180,
                                                     AHV_MENU_WIDTH,155};
        }
        if(previous.paused!=menu.paused || previous.committed!=menu.committed ||
           ahv_menu_seconds(&previous)!=ahv_menu_seconds(&menu))
            damage.rects[damage.count++]=(AhvMenuRect){0,1080,AHV_MENU_WIDTH,128};
        if (damage.count && (!ahv_menu_render(&menu,b->pixels,b->capacity_words,b->stride_words) ||
                             !b->publish(b->context,&damage))) return 0;
        if (menu.committed) return menu.choice;
        b->wait_ms(b->context,16);
    }
}
