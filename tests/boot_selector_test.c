/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "menu.h"
#include "run.h"

typedef struct {
    uint64_t now, first_visible;
    unsigned publications, polls, waits, mode;
    int fail;
    uint32_t *front,*back;
    size_t words,stride;
} Backend;
static uint64_t now_ms(void *v) { return ((Backend *)v)->now; }
static AhvMenuEvent poll(void *v)
{
    Backend *b=v;++b->polls;
    if(b->mode && b->polls==2) return b->mode==1 ? AHV_MENU_INTERACT : AHV_MENU_DOWN;
    if(b->mode && b->polls==100) return AHV_MENU_CONFIRM;
    return AHV_MENU_TICK;
}
static void wait_ms(void *v, uint32_t ms) { Backend *b=v;b->now+=ms;++b->waits; }
static int publish(void *v,const AhvMenuDamage *damage)
{
    Backend *b=v;
    assert(damage && damage->count && damage->count<=3);
    if(!b->publications) {
        assert(damage->count==1 && damage->rects[0].y==0 &&
               damage->rects[0].height==AHV_MENU_HEIGHT);
    } else if(!b->mode) {
        assert(damage->count==1 && damage->rects[0].y==1080 && damage->rects[0].height==128);
    } else if(b->mode==2 && b->publications==1) {
        assert(damage->count==3 && damage->rects[0].y==492 &&
               damage->rects[1].y==672 && damage->rects[2].y==1080);
    }
    assert(ahv_menu_copy_damage(b->front,b->words,b->back,b->words,b->stride,damage));
    if (!b->publications++) { b->now+=2000; b->first_visible=b->now; }
    return !b->fail;
}

int main(void)
{
    AhvMenuEntry entries[] = {
        {313,"iPhone OS 3.1.3","Port not installed",{3,1,3},10,0,0},
        {114,"iPhone OS 1.1.4","iPhone - M68AP",{1,1,4},10,1,0},
        {115,"iPhone OS 1.1.4","iPod - N45AP",{1,1,4},0,1,0},
        {1,"Jumpdrive","Recovery",{0,0,0},0,1,1}
    };
    AhvMenu m;
    assert(ahv_menu_init(&m,entries,4,100));
    assert(m.selected==1 && ahv_menu_seconds(&m)==12);
    assert(ahv_menu_update(&m,AHV_MENU_TICK,1101)==0 && ahv_menu_seconds(&m)==11);
    assert(ahv_menu_update(&m,AHV_MENU_TICK,12099)==0 && ahv_menu_seconds(&m)==1);
    assert(ahv_menu_update(&m,AHV_MENU_TICK,12100)==114);
    assert(ahv_menu_update(&m,AHV_MENU_RECOVERY,13000)==114);
    /* Input at the deadline takes precedence and never starts a different OS. */
    assert(ahv_menu_init(&m,entries,4,0));
    assert(ahv_menu_update(&m,AHV_MENU_DOWN,12000)==0 && m.selected==2 && m.paused);
    assert(ahv_menu_update(&m,AHV_MENU_TICK,100000)==0);
    assert(ahv_menu_update(&m,AHV_MENU_CONFIRM,100001)==115);
    assert(ahv_menu_init(&m,entries,4,0));
    assert(ahv_menu_update(&m,AHV_MENU_UP,1)==0 && m.selected==3);
    assert(ahv_menu_update(&m,AHV_MENU_DOWN,2)==0 && m.selected==1);
    assert(ahv_menu_update(&m,AHV_MENU_RECOVERY,3)==1);
    /* A newer ready version automatically wins; ordering is numeric. */
    entries[0].ready=1;entries[0].version[1]=10;
    assert(ahv_menu_init(&m,entries,4,0) && m.selected==0);
    assert(ahv_menu_update(&m,AHV_MENU_TICK,12000)==313);
    entries[0].ready=0;
    assert(ahv_menu_init(&m,entries,4,UINT64_MAX-12000));
    assert(ahv_menu_update(&m,AHV_MENU_TICK,UINT64_MAX)==114);
    assert(ahv_menu_init(&m,entries,4,500));
    assert(ahv_menu_update(&m,AHV_MENU_TICK,499)==0 && m.paused);
    assert(ahv_menu_update(&m,AHV_MENU_TICK,13000)==0);
    /* Render preserves both guards and each scanline's stride padding. */
    size_t stride=AHV_MENU_WIDTH+7, words=stride*AHV_MENU_HEIGHT;
    uint32_t *storage=malloc((words+2)*sizeof(*storage));assert(storage);
    for(size_t i=0;i<words+2;++i) storage[i]=0xabcdef01u;
    assert(!ahv_menu_render(&m,storage+1,words-1,stride));
    assert(storage[1]==0xabcdef01u);
    assert(ahv_menu_render(&m,storage+1,words,stride));
    assert(storage[0]==0xabcdef01u && storage[words+1]==0xabcdef01u);
    /* The complete title remains centered with a clear margin on both sides. */
    unsigned left=AHV_MENU_WIDTH, right=0, header_pixels=0;
    for (unsigned y=60;y<130;++y) for(unsigned x=0;x<AHV_MENU_WIDTH;++x) {
        uint32_t pixel=storage[1+y*stride+x];
        if(pixel!=0xff101214u) {
            assert(pixel==0xfff0f2f4u && y>=69 && y<118);
            if(x<left) left=x;
            if(x>right) right=x;
            ++header_pixels;
        }
    }
    assert(header_pixels>0 && left>=44 && right<AHV_MENU_WIDTH-44);
    assert(AHV_MENU_WIDTH-1-right>=left && AHV_MENU_WIDTH-1-right-left<=1);
    for(size_t y=0;y<AHV_MENU_HEIGHT;++y)
        for(size_t x=AHV_MENU_WIDTH;x<stride;++x) assert(storage[1+y*stride+x]==0xabcdef01u);
    uint32_t *front=malloc((words+2)*sizeof(*front));assert(front);
    for(size_t i=0;i<words+2;++i) front[i]=0xabcdef01u;
    Backend state={.front=front+1,.back=storage+1,.words=words,.stride=stride};
    AhvMenuBackend backend={&state,storage+1,words,stride,now_ms,poll,publish,wait_ms};
    assert(ahv_menu_run(entries,4,&backend)==114);
    assert(state.now-state.first_visible>=12000 && state.now-state.first_visible<=12016);
    assert(state.publications==13 && state.waits==750);
    assert(front[0]==0xabcdef01u && front[words+1]==0xabcdef01u);
    for(size_t y=0;y<AHV_MENU_HEIGHT;++y)
        for(size_t x=AHV_MENU_WIDTH;x<stride;++x) assert(front[1+y*stride+x]==0xabcdef01u);
    for(unsigned mode=1;mode<=2;++mode) {
        state=(Backend){.front=front+1,.back=storage+1,.words=words,.stride=stride,.mode=mode};
        assert(ahv_menu_run(entries,4,&backend)==(mode==1?114u:115u));
        assert(state.publications==3 && state.waits==99);
        /* The fully copied dirty bands equal a complete final render. */
        for(size_t y=0;y<AHV_MENU_HEIGHT;++y)
            for(size_t x=0;x<AHV_MENU_WIDTH;++x)
                assert(front[1+y*stride+x]==storage[1+y*stride+x]);
    }
    AhvMenuDamage invalid={.rects={{0,1080,720,128},{0,1440,720,1}},.count=2};
    uint32_t saved=front[1+1080*stride];storage[1+1080*stride]^=1;
    assert(!ahv_menu_copy_damage(front+1,words,storage+1,words,stride,&invalid));
    assert(front[1+1080*stride]==saved);
    invalid.count=1;
    assert(!ahv_menu_copy_damage(storage+1,words,storage+1,words,stride,&invalid));
    state.fail=1;assert(ahv_menu_run(entries,4,&backend)==0);
    free(front);
    free(storage);
    entries[1].ready=entries[2].ready=0;
    assert(ahv_menu_init(&m,entries,4,0) && m.selected==3);
    assert(ahv_menu_update(&m,AHV_MENU_TICK,12000)==1);
    entries[3].ready=0;assert(!ahv_menu_init(&m,entries,4,0));entries[3].ready=1;
    entries[0].id=1;assert(!ahv_menu_init(&m,entries,4,0));entries[0].id=313;
    assert(!ahv_menu_init(&m,entries,9,0));
    assert(!ahv_menu_init(0,entries,4,0));
    puts("boot_selector_test: PASS");
    return 0;
}
