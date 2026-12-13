/* Original disposable camera trial input. Pinned to the verified input ELF.
 * No repeated gestures: stop on missing acknowledgments or existing touch. */
#include "camera_backend.h"
#define W(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define FN(a,t) ((t)(uintptr_t)(a))
#define VF(p,o,t) FN(W(W((uintptr_t)(p))+(o)),t)
static void *ui_timer;
static AhvCameraPrint ui_log;
static uint64_t ui_at;
static uint32_t step, retries, awaiting, last_read, started, done;
enum { TEST_KEYS=0xc06dfe78, TEST_TOUCH=0xc06dfe8c,
       DRIVER=0xc06dfa80, RUNNING=0xc06dfabc, PENDING=0xc06dfac4,
       READS=0xc06dfe00, TOUCH_DOWNS=0xc06dfec0 };
void ahv_camera_ui_stop(void);
static void arm(uint32_t us)
{
    if(FN(0xc01420fd,int32_t (*)(void *,uint32_t))(ui_timer,us))ahv_camera_ui_stop();
}
void ahv_camera_ui_stop(void)
{
    if(done)return;
    done=1;
    if(ui_timer)FN(0xc0142029,void (*)(void *))(ui_timer);
    if(started) { W(TEST_KEYS)=0;W(TEST_TOUCH)=1;started=0; }
    __asm__ volatile("dsb sy" ::: "memory");
}
static void contact(uint32_t value)
{
    last_read=W(READS);awaiting=1;retries=0;W(TEST_TOUCH)=value;
    __asm__ volatile("dsb sy" ::: "memory");
}
static void tick(void *owner,void *sender)
{
    (void)owner;(void)sender;
    if(done)return;
    if(ahv_camera_backend_ticks()<ui_at) { arm(100000);return; }
    if(awaiting) {
        if(W(READS)==last_read || W(PENDING)) {
            if(++retries<30) { arm(100000);return; }
            ui_log("AppleHV camera UI trial: missing acknowledgment step=%u reads=%u\n",step,W(READS));
            ahv_camera_ui_stop();return;
        }
        awaiting=0;
    }
    uint32_t delay=300000;
    switch(step) {
    case 0:
        if(!W(DRIVER) || !W(RUNNING) || W(TEST_TOUCH) || W(TEST_KEYS) || W(TOUCH_DOWNS)) {
            ui_log("AppleHV camera UI trial: skipped driver=%u running=%u prior_touches=%u\n",
                !!W(DRIVER),W(RUNNING),W(TOUCH_DOWNS));ahv_camera_ui_stop();return;
        }
        started=1;W(TEST_KEYS)=2;break; /* Existing Home mapping; wake display. */
    case 1: W(TEST_KEYS)=0;delay=1000000;break;
    case 2: contact(0x80000000u|(1110u<<10)|150u);break;
    case 3: contact(0x80000000u|(1110u<<10)|240u);break;
    case 4: contact(0x80000000u|(1110u<<10)|330u);break;
    case 5: contact(0x80000000u|(1110u<<10)|420u);break;
    case 6: contact(0x80000000u|(1110u<<10)|510u);break;
    case 7: contact(0x80000000u|(1110u<<10)|600u);break;
    case 8: contact(1);delay=1000000;break;
    case 9: W(TEST_TOUCH)=0;delay=1000000;break;
    case 10: contact(0x80000000u|(360u<<10)|600u);break;
    case 11: contact(1);break;
    default:
        W(TEST_TOUCH)=0;done=1;started=0;
        ui_log("AppleHV camera UI trial: input complete reads=%u app_result_pending=1\n",W(READS));
        return;
    }
    __asm__ volatile("dsb sy" ::: "memory");
    ui_log("AppleHV camera UI trial: step=%u reads=%u\n",step,W(READS));
    ++step;arm(delay);
}
void ahv_camera_ui_start(void *owner,void *loop,AhvCameraPrint print)
{
    ui_log=print;ui_at=ahv_camera_backend_ticks()+1440000000u;
    ui_timer=FN(0xc0141fb9,void *(*)(void *,void *))(owner,tick);
    if(!ui_timer || VF(loop,0x68,int32_t (*)(void *,void *))(loop,ui_timer)) {
        if(ui_timer)VF(ui_timer,0x1c,void (*)(void *))(ui_timer);
        ui_timer=0;done=1;print("AppleHV camera UI trial: timer unavailable\n");return;
    }
    print("AppleHV camera UI trial: scheduled once after 60 seconds\n");arm(100000);
}
