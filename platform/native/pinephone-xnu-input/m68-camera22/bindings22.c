int ahv_camera_usb_begin(void);
int ahv_camera_usb_active(void);
int ahv_camera_usb_check(void);
int ahv_camera_usb_end(void);
static void *usb_timer;
/* Original exact-build compatibility glue; retained privately with its pins. */
#include "camera_bridge.h"
#include "camera_backend.h"
#include "camera_memory.h"
#define W(p,o) (*(uint32_t *)((uint8_t *)(uintptr_t)(p)+(o)))
#define F(a,t) ((t)(uintptr_t)(a))
#define V(p,o,t) F(W(W(p,0),o),t)
typedef void (*Print)(const char *,...);
typedef uintptr_t (*MapIO)(uintptr_t,uint32_t);
typedef uintptr_t (*MapDevice)(uintptr_t,uintptr_t,uintptr_t,uint32_t);
static Print log_line;
static MapDevice original_map_device;
static int read_table_word(void *ctx,uint32_t physical,uint32_t *value)
{
    (void)ctx;
    if(physical<0x50000000u || physical>=0x57400000u || (physical&3u))return -1;
    *value=*(volatile uint32_t *)(uintptr_t)(physical+0x70000000u);
    return 0;
}
static uintptr_t map_camera_memory(uintptr_t va,uintptr_t pa,uintptr_t end,uint32_t prot)
{
    if(pa!=0x59000000u || end!=0x59300000u)
        return original_map_device(va,pa,end,prot);
    uint32_t ttbr1,ttbcr,sctlr;
    __asm__ volatile("mrc p15,0,%0,c2,c0,1" : "=r"(ttbr1));
    __asm__ volatile("mrc p15,0,%0,c2,c0,2" : "=r"(ttbcr));
    __asm__ volatile("mrc p15,0,%0,c1,c0,0" : "=r"(sctlr));
    int rc=prot==3 ? ahv_camera_check_cached_ring(read_table_word,0,ttbr1,ttbcr,sctlr,va) : -1;
    log_line("AppleHV camera memory: cached=%u error=%d va=%08x pa=%08x bytes=%u ttbr1=%08x ttbcr=%08x sctlr=%08x\n",
        !rc,rc,(uint32_t)va,(uint32_t)pa,(uint32_t)(end-pa),ttbr1,ttbcr,sctlr);
    return rc ? 0 : va+(end-pa);
}
static void *provider, *sensor, *timer, *gate;
static AhvCameraBridge bridge;
static int backend_failed;
static uint32_t requests_seen, completions, still_requests, still_completions, transfers;
static int timer_running, capture_active;
static uint64_t last_activity, first_delivered;
static uint32_t perf_count, perf_poll, perf_deliver, perf_release;
extern void ahv_camera_ui_start(void *,void *,Print);
extern void ahv_camera_ui_stop(void);
enum { LOCKED = 1, PREPARED = 2, CLIENT_HELD = 4 };
extern void __aeabi_memclr4(void *,size_t);
static void release_object(void *p) { if(p) V(p,0x1c,void (*)(void *))(p); }
static void retain_object(void *p) { V(p,0x18,void (*)(void *))(p); }
static void *find_service(const char *name)
{
    void *dictionary=F(0xc0135551,void *(*)(const char *,uint32_t))(name,0);
    uint32_t timeout[2]={0,0};
    return dictionary ? F(0xc01351df,void *(*)(void *,void *))(dictionary,timeout) : 0;
}
/* Only the exact Samsung JPEG class is unavailable on this hardware.
 * Reject its optional six-argument client open, including future instances;
 * the stock Camera encoder then uses its existing CPU implementation. */
static int32_t unavailable_jpeg_client(void *service,void *task,void *security,
                                     uint32_t type,void *properties,void **client)
{
    (void)service;(void)security;(void)type;(void)properties;
    (void)task;
    if(client)*client=0;
    log_line("AppleHV camera JPEG: client open unsupported; use software encoder\n");
    return AHV_CAMERA_BRIDGE_UNSUPPORTED;
}
static int unavailable_jpeg(void)
{
    volatile uint32_t *slot=(volatile uint32_t *)(0xc03a69c4u+0x250u);
    if(*slot!=0xc03a43dc || slot[1]!=0xc013608d ||
       *(volatile uint32_t *)0xc03a402c!=0xc03a69c4 ||
       *(volatile uint32_t *)0xc03a43dc!=0xe92d40f0 ||
       *(volatile uint32_t *)0xc03a43e0!=0xe28d700c) {
        log_line("AppleHV camera JPEG: rejected class guard\n");
        return 0;
    }
    *slot=(uintptr_t)unavailable_jpeg_client;
    __asm__ volatile("dsb sy" ::: "memory");
    int ready=*slot==(uintptr_t)unavailable_jpeg_client;
    log_line("AppleHV camera JPEG: unavailable=%u class-only client guard; software fallback enabled=%u\n",
        ready,ready);
    return ready;
}
/* Register the exact legacy service class with a native-owned work loop.
 * Its Samsung register/IRQ start routine is deliberately not entered. */
static int create_provider(void)
{
    int loaded=F(0xc013ea89,int (*)(const char *,int))
        ("com.apple.driver.AppleH1CameraInterface",0);
    int family=F(0xc013ea89,int (*)(const char *,int))
        ("com.apple.iokit.IOCameraFamily",0);
    void *root=find_service("IOCoreSurfaceRoot");
    log_line("AppleHV camera app: load H1=%u family=%u root=%p\n",loaded,family,root);
    if(!loaded || !family || !root)return 0;
    provider=F(0xc01227a1,void *(*)(const char *))("AppleH1CamIn");
    if(!provider || W(provider,0)!=0xc038db94 ||
       !V(provider,0x6c,int (*)(void *,void *))(provider,0))return 0;
    /* This exact class is 0xd4 bytes; its IOService base occupies 0x50. */
    __aeabi_memclr4((uint8_t *)provider+0x50,0x84);
    retain_object(root);W(provider,0x54)=(uintptr_t)root;
    void *loop=F(0xc013fc0b,void *(*)(void))();
    if(!loop)return 0;
    W(provider,0x68)=(uintptr_t)loop;
    gate=F(0xc01409b1,void *(*)(void *,void *))(provider,0);
    if(!gate || V(loop,0x68,int32_t (*)(void *,void *))(loop,gate))return 0;
    W(provider,0x58)=(uintptr_t)gate;
    W(provider,0x70)=(uintptr_t)provider+0x70;W(provider,0x74)=W(provider,0x70);
    void *parent=F(0xc01339ed,void *(*)(void))();
    if(!parent || !V(provider,0x1d0,int (*)(void *,void *))(provider,parent))return 0;
    F(0xc0130e11,int (*)(void *,const char *,const char *))
        (provider,"AppleHV backend","native OV5640 continuous capture");
    return 1;
}
static int32_t unsupported_method(void *client)
{
    static unsigned count;
    if(++count<=8)log_line("AppleHV camera app: unsupported method client=%p count=%u\n",client,count);
    return AHV_CAMERA_BRIDGE_UNSUPPORTED;
}
static int32_t finish(void *ctx,AhvCameraDestination *d,int produced)
{
    (void)ctx;
    if(produced) {
        uintptr_t begin=(uintptr_t)d->bgra.pixels & ~(uintptr_t)63;
        uintptr_t end=(uintptr_t)d->bgra.pixels+d->bgra.bytes;
        __asm__ volatile("dsb sy" ::: "memory");
        for(uintptr_t line=begin;line<end;line+=64)
            __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(line) : "memory");
        __asm__ volatile("dsb sy" ::: "memory");
    }
    int32_t rc=0;
    if(d->ownership&PREPARED) {
        rc=V(d->descriptor,0xa4,int32_t (*)(uintptr_t,uint32_t))(d->descriptor,1);
        d->ownership&=~PREPARED;
    }
    if(d->ownership&LOCKED) {
        int32_t unlock=V(d->surface,0x6c,int32_t (*)(uintptr_t,uint32_t))(d->surface,0);
        if(!rc)rc=unlock;
        d->ownership&=~LOCKED;
    }
    return rc;
}
static void release(void *ctx,uintptr_t client,AhvCameraDestination *d)
{
    (void)finish(ctx,d,0);
    release_object((void *)d->mapping);
    if(d->surface)V(d->surface,0x58,void (*)(uintptr_t))(d->surface);
    if(d->ownership&CLIENT_HELD)release_object((void *)client);
    *d=(AhvCameraDestination){0};
}
static int32_t acquire(void *ctx,uintptr_t client,uint32_t id,AhvCameraDestination *d)
{
    (void)ctx;
    if(!W(client,0x88) || W(client,0x78)!=(uintptr_t)provider ||
       !*(uint8_t *)(client+0x7c))return AHV_CAMERA_BRIDGE_ARGUMENT;
    uintptr_t root=W(provider,0x54);
    uintptr_t surface=V(root,0x35c,uintptr_t (*)(uintptr_t,uint32_t))(root,id);
    if(!surface)return AHV_CAMERA_BRIDGE_ARGUMENT;
    *d=(AhvCameraDestination){.surface=surface,.format=W(surface,0x48),.port=W(client,0x88)};
    d->bgra=(AhvBgraSurface){0,W(surface,0x50),W(surface,0x38),W(surface,0x3c),W(surface,0x40)};
    int32_t rc=AHV_CAMERA_BRIDGE_ARGUMENT;
    if(requests_seen<=8)log_line("AppleHV camera app: destination id=%u format=%08x size=%ux%u stride=%u bytes=%u\n",
        id,d->format,d->bgra.width,d->bgra.height,d->bgra.stride,(unsigned)d->bgra.bytes);
    int preview=d->format==0x42475241 && d->bgra.width==304 && d->bgra.height==400 &&
        d->bgra.stride==1216 && d->bgra.bytes>=486400 && d->bgra.bytes<=0x80000;
    int thumbnail=d->format==0x42475241 && d->bgra.width==400 && d->bgra.height==300 &&
        d->bgra.stride==1600 && d->bgra.bytes>=480000 && d->bgra.bytes<=0x80000;
    int still=d->format==0x79757673 && d->bgra.width==640 && d->bgra.height==480 &&
        d->bgra.stride==1280 && d->bgra.bytes>=614400 && d->bgra.bytes<=0x100000;
    if(!preview && !thumbnail && !still)goto failed;
    if(!preview)log_line("AppleHV camera still: surface=%u format=%08x size=%ux%u stride=%u bytes=%u\n",
        id,d->format,d->bgra.width,d->bgra.height,d->bgra.stride,(unsigned)d->bgra.bytes);
    rc=V(surface,0x68,int32_t (*)(uintptr_t,uint32_t))(surface,1);
    /* This ABI increments its lock count before a fallible pin operation. */
    d->ownership|=LOCKED;
    if(rc)goto failed;
    d->descriptor=V(surface,0x78,uintptr_t (*)(uintptr_t))(surface);
    if(!d->descriptor){rc=AHV_CAMERA_BRIDGE_ARGUMENT;goto failed;}
    if(F(0xc0146ab5,uint32_t (*)(uintptr_t))(d->descriptor)<d->bgra.bytes) {
        rc=AHV_CAMERA_BRIDGE_ARGUMENT;goto failed;
    }
    rc=V(d->descriptor,0xa0,int32_t (*)(uintptr_t,uint32_t))(d->descriptor,1);
    if(rc)goto failed;
    d->ownership|=PREPARED;
    d->mapping=F(0xc014839b,uintptr_t (*)(uintptr_t,uint32_t))(d->descriptor,0);
    if(!d->mapping){rc=AHV_CAMERA_BRIDGE_IO_ERROR;goto failed;}
    d->bgra.pixels=(volatile uint8_t *)F(0xc01480d1,uintptr_t (*)(uintptr_t))(d->mapping);
    if(!d->bgra.pixels){rc=AHV_CAMERA_BRIDGE_IO_ERROR;goto failed;}
    retain_object((void *)client);d->ownership|=CLIENT_HELD;
    if(requests_seen<=8)log_line("AppleHV camera app: surface id=%u object=%p map=%p bytes=%u BGRA=%ux%u stride=%u\n",
        id,(void *)surface,d->bgra.pixels,(unsigned)d->bgra.bytes,d->bgra.width,d->bgra.height,d->bgra.stride);
    return 0;
failed:
    log_line("AppleHV camera app: acquire failed error=%08x ownership=%u\n",(uint32_t)rc,d->ownership);
    release(ctx,client,d);return rc;
}
static int32_t complete(void *ctx,uintptr_t client,const AhvCameraRequest *r,
                         uint32_t port,int32_t result)
{
    (void)ctx;(void)client;
    uint32_t reference[8]={0},argument=r->argument;
    F(0xc01508d9,void (*)(uint32_t *,uint32_t,uint32_t,uint32_t))
        (reference,port,r->callback,r->refcon);
    int32_t rc=F(0xc0150c13,int32_t (*)(uint32_t *,int32_t,uint32_t *,uint32_t))
        (reference,result,&argument,1);
    if(r->mode==1)log_line("AppleHV camera still: complete=%u surface=%u result=%08x notify=%08x\n",
        ++still_completions,r->surface_id,(uint32_t)result,(uint32_t)rc);
    if(++completions<=8)log_line("AppleHV camera app: complete=%u surface=%u result=%08x notify=%08x argument=%08x\n",
        completions,r->surface_id,(uint32_t)result,(uint32_t)rc,argument);
    return rc;
}
static int32_t stop_capture(int32_t reason)
{
    int32_t rc=0;
    F(0xc0142029,void (*)(void *))(timer);timer_running=0;
    if(capture_active) {
        rc=ahv_camera_backend_end();capture_active=0;
        if(rc)backend_failed=1;
    }
    ahv_camera_bridge_cancel(&bridge,0,reason);
    return rc;
}
static void tick(void *owner,void *sender)
{
    (void)owner;(void)sender;timer_running=0;
    uint64_t now=ahv_camera_backend_ticks();
    /* Give the app time to return completed buffers; warmup and conversion
     * are activity, not an idle interval measured from the initial request. */
    if(!capture_active) {
        if(!bridge.count)return;
        int rc=ahv_camera_backend_begin();
        if(rc) {
            backend_failed=1;stop_capture(AHV_CAMERA_BRIDGE_IO_ERROR);return;
        }
        capture_active=1;
    }
    if(!bridge.count && now-last_activity>=72000000u) {
        log_line("AppleHV camera app: idle stop delivered=%u failed=%u\n",bridge.delivered,bridge.failed);
        stop_capture(AHV_CAMERA_BRIDGE_ABORTED);return;
    }
    AhvCapturedFrame f;
    uint64_t phase=ahv_camera_backend_ticks();
    int rc=ahv_camera_backend_poll(&f);
    perf_poll+=(uint32_t)(ahv_camera_backend_ticks()-phase);
    if(rc<0) {
        backend_failed=1;stop_capture(AHV_CAMERA_BRIDGE_IO_ERROR);return;
    }
    if(!rc) {
        if(bridge.count) {
            if(!bridge.delivered) {
                AhvStreamSample sample;
                rc=ahv_camera_backend_sample(&f,&sample);
                if(!rc)log_line("AppleHV camera app sample: sequence=%u crc=%08x min=%u max=%u mean_milli=%u shutter=%u gain=%u ae=%u\n",
                    f.sequence,sample.stats.crc32,sample.stats.luma_min,sample.stats.luma_max,
                    sample.stats.mean_milli,sample.exposure_lines,sample.gain16,sample.ae_average);
            }
            phase=ahv_camera_backend_ticks();
            if(!rc)rc=ahv_camera_bridge_deliver(&bridge,f.pixels,f.bytes,f.width,f.height,f.stride,3);
            perf_deliver+=(uint32_t)(ahv_camera_backend_ticks()-phase);
            if(!rc) {
                uint64_t done=ahv_camera_backend_ticks();
                last_activity=done;
                if(!first_delivered)first_delivered=done;
                if(bridge.delivered<=3 || !(bridge.delivered%30))
                    log_line("AppleHV camera app frames: delivered=%u sequence=%u elapsed_ticks=%u queue=%u\n",
                        bridge.delivered,f.sequence,(uint32_t)(done-first_delivered),bridge.count);
            }
        }
        phase=ahv_camera_backend_ticks();
        int released=ahv_camera_backend_release(f.index);
        perf_release+=(uint32_t)(ahv_camera_backend_ticks()-phase);
        if(++perf_count==30) {
            log_line("AppleHV camera perf: frames=%u poll=%u deliver=%u release=%u ticks_hz=24000000\n",perf_count,perf_poll,perf_deliver,perf_release);
            perf_count=perf_poll=perf_deliver=perf_release=0;
        }
        if(rc || released) {
            backend_failed=1;stop_capture(AHV_CAMERA_BRIDGE_IO_ERROR);return;
        }
    }
    rc=F(0xc01420fd,int32_t (*)(void *,uint32_t))(timer,1000);
    if(rc) { backend_failed=1;stop_capture(rc); }
    else timer_running=1;
}
static int32_t submit_action(void *owner,void *client,void *request,void *size,void *unused)
{
    (void)owner;(void)unused;
    if(backend_failed)return AHV_CAMERA_BRIDGE_UNSUPPORTED;
    ahv_camera_ui_stop();
    if(!*(uint8_t *)((uintptr_t)client+0x7c))return AHV_CAMERA_BRIDGE_ABORTED;
    int32_t rc=ahv_camera_bridge_submit(&bridge,(uintptr_t)client,request,(uintptr_t)size);
    if(!rc) {
        last_activity=ahv_camera_backend_ticks();
        if(!timer_running) {
            rc=F(0xc01420fd,int32_t (*)(void *,uint32_t))(timer,1000);
            if(!rc)timer_running=1;
        }
    }
    if(rc)log_line("AppleHV camera app: submit rejected error=%08x bytes=%u queued=%u\n",(uint32_t)rc,(uint32_t)(uintptr_t)size,bridge.count);
    if(rc && bridge.count)stop_capture(rc);
    return rc;
}
static void report_bitmap_stats(void)
{
    /* Called only from the external request thread, before taking the gate.
     * copyinmap validates user memory; never dereference an EL0 pointer here. */
    void *task=F(0xc0026055,void *(*)(void))();
    void *map=F(0xc002b72b,void *(*)(void *))(task);
    if(!map)return;
    uint32_t v[16]={0};
    int rc=F(0xc003bd81,int (*)(void *,uint32_t,void *,uint32_t))(map,0x2f101000,v,sizeof(v));
    uint32_t t[22]={0},seq=0;
    int trc=F(0xc003bd81,int (*)(void *,uint32_t,void *,uint32_t))
        (map,0x2f101040,t,sizeof(t));
    if(!trc)trc=F(0xc003bd81,int (*)(void *,uint32_t,void *,uint32_t))
        (map,0x2f101048,&seq,sizeof(seq));
    F(0xc003dc3d,void (*)(void *))(map);
    if(!trc && t[0]==0x43545243 && t[1]==1 && !(t[2]&1) && t[2]==seq && t[3])
        log_line("AppleHV camera image: serial=%u buffer=%u renders=%u last_use=%u insert=%08x:%08x first=%08x:%08x release=%08x:%08x next=%08x:%08x capacity=%u budget=%u max_use=%u state=%08x found=%u missed=%u\n",
            t[8],t[9],t[10],t[11],t[13],t[12],t[15],t[14],t[17],t[16],t[19],t[18],t[5],t[6],t[7],t[20],t[21],t[4]);
    if(!rc && v[0]==0x43414d51 && v[1]==1)
        log_line("AppleHV camera queue: accepted=%u dropped=%u released=%u selected=%u renders=%u skipped=%u unknown=%u error=%08x first=%08x:%08x last=%08x:%08x no_space=%u other_drop=%u\n",
            v[2],v[3],v[4],v[5],v[6],v[7],v[8],v[9],v[11],v[10],v[13],v[12],v[14],v[15]);
}
int32_t ahv_camera_app_capture(void *client,const void *request,uint32_t size)
{
    ++requests_seen;
    if(requests_seen<=3 || !(requests_seen%30))report_bitmap_stats();
    if(requests_seen<=8)log_line("AppleHV camera app: request=%u bytes=%u client=%p\n",requests_seen,size,client);
    if(size==sizeof(AhvCameraRequest) && request) {
        AhvCameraRequest r;
        for(unsigned i=0;i<sizeof(r);++i)((uint8_t *)&r)[i]=((const uint8_t *)request)[i];
        if(r.mode)log_line("AppleHV camera still: request=%u mode=%u size=%ux%u crop=%ux%u flags=%u surface=%u\n",
            ++still_requests,r.mode,r.sensor_width,r.sensor_height,r.crop_width,r.crop_height,r.flags,r.surface_id);
    }
    return V(gate,0x8c,int32_t (*)(void *,void *,void *,const void *,uintptr_t,void *))
        (gate,submit_action,client,request,size,0);
}
static int32_t transfer_action(void *owner,void *client,void *request,void *size,void *unused)
{
    (void)owner;(void)unused;
    if(!*(uint8_t *)((uintptr_t)client+0x7c))return AHV_CAMERA_BRIDGE_ABORTED;
    int32_t rc=ahv_camera_bridge_transfer(&bridge,(uintptr_t)client,request,(uintptr_t)size);
    log_line("AppleHV camera still: thumbnail=%u error=%08x bytes=%u\n",++transfers,(uint32_t)rc,(uint32_t)(uintptr_t)size);
    return rc;
}
int32_t ahv_camera_app_transfer(void *client,const void *request,uint32_t size)
{
    return V(gate,0x8c,int32_t (*)(void *,void *,void *,const void *,uintptr_t,void *))
        (gate,transfer_action,client,request,size,0);
}
static int32_t abort_action(void *owner,void *client,void *a,void *b,void *c)
{
    (void)owner;(void)a;(void)b;(void)c;
    if(!*(uint8_t *)((uintptr_t)client+0x7c))return AHV_CAMERA_BRIDGE_ABORTED;
    uint32_t before=bridge.cancelled;
    ahv_camera_bridge_cancel(&bridge,(uintptr_t)client,AHV_CAMERA_BRIDGE_ABORTED);
    last_activity=ahv_camera_backend_ticks();
    log_line("AppleHV camera still: aborted=%u remaining=%u\n",bridge.cancelled-before,bridge.count);
    return 0;
}
int32_t ahv_camera_app_abort(void *client)
{
    return V(gate,0x8c,int32_t (*)(void *,void *,void *,void *,void *,void *))
        (gate,abort_action,client,0,0,0);
}
static int32_t close_action(void *owner,void *client,void *a,void *b,void *c)
{
    (void)owner;(void)a;(void)b;(void)c;
    int active=*(uint8_t *)((uintptr_t)client+0x7c);
    *(uint8_t *)((uintptr_t)client+0x7c)=0;
    ahv_camera_bridge_cancel(&bridge,(uintptr_t)client,AHV_CAMERA_BRIDGE_ABORTED);
    if(!bridge.count)stop_capture(AHV_CAMERA_BRIDGE_ABORTED);
    return active;
}
int32_t ahv_camera_app_close(void *client)
{
    int active=gate ? V(gate,0x8c,int32_t (*)(void *,void *,void *,void *,void *,void *))
        (gate,close_action,client,0,0,0) : 0;
    if(!active)return 0;
    /* Original close also cancels the Samsung hardware queue. Our gate has
     * cancelled native work; retain the original stop and detach lifecycle. */
    V(client,0x178,void (*)(void *,void *))(client,provider);
    V(client,0x1d4,void (*)(void *,void *))(client,provider);
    return 0;
}
static void usb_tick(void *owner,void *sender)
{
    (void)owner;(void)sender;
    int rc=ahv_camera_usb_check();
    if(rc)log_line("AppleHV USB input: monitor error=%d active=%u\n",rc,ahv_camera_usb_active());
    if(ahv_camera_usb_active() && F(0xc01420fd,int32_t (*)(void *,uint32_t))(usb_timer,2000000))
        (void)ahv_camera_usb_end();
}
static int32_t shutdown_action(void *owner,void *a,void *b,void *c,void *d)
{
    (void)owner;(void)a;(void)b;(void)c;(void)d;
    backend_failed=1;ahv_camera_ui_stop();
    if(usb_timer) {
        F(0xc0142029,void (*)(void *))(usb_timer);
        (void)ahv_camera_usb_end();
    }
    return stop_capture(AHV_CAMERA_BRIDGE_ABORTED);
}
/* Runs in the existing reboot thread before BSD boot/unmount begins. The
 * camera work loop is still live; the command gate joins any conversion. */
void ahv_camera_app_bsd_boot(uint32_t mode,uint32_t flags,void *command)
{
    int32_t rc=0;
    if(gate && timer)rc=V(gate,0x8c,int32_t (*)(void *,void *,void *,void *,void *,void *))
        (gate,shutdown_action,0,0,0,0);
    if(log_line)log_line("AppleHV camera app shutdown: error=%d stopped=%u pending=%u\n",
        rc,!capture_active,bridge.count);
    if(!rc)F(0xc00fd58d,void (*)(uint32_t,uint32_t,void *))(mode,flags,command);
}
void ahv_camera_native_probe(volatile uint32_t *rsb,Print print,MapIO map_io,MapDevice map_device)
{
    log_line=print;
    original_map_device=map_device;
    ahv_camera_backend_configure(rsb,print,map_io,map_camera_memory);
    if(provider)return;
    volatile uint32_t *capture_slot=(volatile uint32_t *)0xc038e3ac;
    volatile uint32_t *close_slot=(volatile uint32_t *)0xc038e2ec;
    if(*capture_slot!=0xc038d274 || *close_slot!=0xc038d100 ||
       *(volatile uint32_t *)0xc038e394!=0xc038d224 ||
       *(volatile uint32_t *)0xc038e3c4!=0xc038d254 ||
       *(volatile uint32_t *)0xc038e3dc!=0xc038d2a4 ||
       find_service("IOCameraSensor")) {
        log_line("AppleHV camera app: install rejected guards or existing sensor\n");return;
    }
    if(!unavailable_jpeg())return;
    if(find_service("AppleH1CamIn") || !create_provider()) {
        log_line("AppleHV camera app: native H1 provider setup failed\n");return;
    }
    AhvCameraBridgeIO io={0,acquire,release,finish,complete};
    if(ahv_camera_bridge_init(&bridge,&io))return;
    void *loop=V(provider,0x34c,void *(*)(void *))(provider);
    timer=F(0xc0141fb9,void *(*)(void *,void *))(provider,tick);
    if(!loop || !timer || V(loop,0x68,int32_t (*)(void *,void *))(loop,timer)) {
        log_line("AppleHV camera app: timer unavailable\n");release_object(timer);timer=0;provider=0;return;
    }
    sensor=F(0xc0438430,void *(*)(void))();
    int ready=sensor && V(sensor,0x6c,int (*)(void *,void *))(sensor,0);
    if(ready)ready=F(0xc0130e11,int (*)(void *,const char *,const char *))
        (sensor,"IOUserClientClass","IOCameraSensorUserClient");
    if(ready)ready=F(0xc0130e11,int (*)(void *,const char *,const char *))
        (sensor,"AppleHV backend","OV5640 native four-buffer capture");
    if(ready)ready=V(sensor,0x1d0,int (*)(void *,void *))(sensor,provider);
    if(ready) {
        /* Capture, synchronous thumbnail conversion and queue abort are
         * original native operations. The separate scalar method stays closed. */
        *(volatile uint32_t *)0xc038e394=(uintptr_t)ahv_camera_app_transfer;
        *(volatile uint32_t *)0xc038e3c4=(uintptr_t)unsupported_method;
        *(volatile uint32_t *)0xc038e3dc=(uintptr_t)ahv_camera_app_abort;
        *capture_slot=(uintptr_t)ahv_camera_app_capture;
        *close_slot=(uintptr_t)ahv_camera_app_close;
        __asm__ volatile("dsb sy" ::: "memory");
        ready=V(sensor,0x174,int (*)(void *,void *))(sensor,provider);
        if(ready)V(provider,0x16c,void (*)(void *,uint32_t))(provider,0);
        if(!ready) {
            *capture_slot=0xc038d274;*close_slot=0xc038d100;
            *(volatile uint32_t *)0xc038e394=0xc038d224;
            *(volatile uint32_t *)0xc038e3c4=0xc038d254;
            *(volatile uint32_t *)0xc038e3dc=0xc038d2a4;
            V(sensor,0x1d4,void (*)(void *,void *))(sensor,provider);
        }
    }
    if(!ready) {
        release_object(sensor);sensor=0;
        V(loop,0x6c,int32_t (*)(void *,void *))(loop,timer);
        release_object(timer);timer=0;provider=0;
        log_line("AppleHV camera app: sensor publication failed\n");return;
    }
    log_line("AppleHV camera app: published sensor=%p H1=%p gate=%p timer=%p capture_hook=%p\n",
        sensor,provider,gate,timer,ahv_camera_app_capture);
    /* Same camera work loop serializes capture power and USB policy I/O.
     * Only this owner-reviewed laptop experiment supplies the 900 mA budget. */
    usb_timer=F(0xc0141fb9,void *(*)(void *,void *))(provider,usb_tick);
    if(usb_timer && !V(loop,0x68,int32_t (*)(void *,void *))(loop,usb_timer)) {
        (void)ahv_camera_usb_begin();
        if(ahv_camera_usb_active() && F(0xc01420fd,int32_t (*)(void *,uint32_t))(usb_timer,2000000))
            (void)ahv_camera_usb_end();
    } else { release_object(usb_timer);usb_timer=0; }
    ahv_camera_ui_start(provider,loop,print);
}
