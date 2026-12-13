/* SPDX-License-Identifier: MIT */
/* Original CPU endpoint for the exact-build stock AppleJPEGDriver client.
 * Samsung controller start/interrupt/decoder methods are never invoked. */
#include "camera_backend.h"
#include "camera_kernel_jpeg_bridge.h"
#include "camera_abi.h"
#include "camera_kernel_jpeg_abi.h"

#define WORD(p,o) (*(uint32_t *)((uintptr_t)(p)+(o)))
#define CALL(a,t) ((t)(uintptr_t)(a))
#define METHOD(p,o,t) CALL(WORD(WORD(p,0),o),t)
static AhvCameraPrint print;
static void *provider, *gate;
static uint32_t stopped, requests;
enum { LOCKED = 1, PREPARED = 2 };

static void release_object(void *object)
{
    if (object) METHOD(object,AHV_CAMERA_RELEASE_SLOT,void (*)(void *))(object);
}
static void *find_service(const char *name)
{
    void *matching = CALL(AHV_CAMERA_MATCHING,void *(*)(const char *,uint32_t))(name,0);
    uint32_t timeout[2] = {0,0};
    return matching ? CALL(AHV_CAMERA_WAIT_SERVICE,void *(*)(void *,void *))(matching,timeout) : 0;
}
static int32_t finish(void *context, AhvKernelJpegSurface *s, int produced)
{
    (void)context;
    if (produced) {
        uintptr_t end = (uintptr_t)s->data.pixels+s->data.bytes;
        __asm__ volatile("dsb sy" ::: "memory");
        for (uintptr_t line = (uintptr_t)s->data.pixels & ~(uintptr_t)63; line < end; line += 64)
            __asm__ volatile("mcr p15,0,%0,c7,c10,1" :: "r"(line) : "memory");
        __asm__ volatile("dsb sy" ::: "memory");
    }
    int32_t rc = 0;
    if (s->ownership & PREPARED) {
        rc = METHOD(s->descriptor,AHV_CAMERA_COMPLETE_SLOT,int32_t (*)(uintptr_t,uint32_t))(
            s->descriptor,AHV_CAMERA_DIRECTION);
        s->ownership &= ~PREPARED;
    }
    if (s->ownership & LOCKED) {
        int32_t unlocked = METHOD(s->surface,AHV_CAMERA_UNLOCK_SLOT,
            int32_t (*)(uintptr_t,uint32_t,void *))(s->surface,0,0);
        if (!rc) rc = unlocked;
        s->ownership &= ~LOCKED;
    }
    return rc;
}
static void release(void *context, AhvKernelJpegSurface *s)
{
    (void)finish(context,s,0);
    release_object((void *)s->mapping);
    if (s->surface) METHOD(s->surface,AHV_CAMERA_SURFACE_RELEASE_SLOT,
        void (*)(uintptr_t))(s->surface);
    for (size_t n=0;n<sizeof(*s);++n) ((volatile uint8_t *)s)[n]=0;
}
static int32_t acquire(void *context, uint32_t id, int writing, AhvKernelJpegSurface *s)
{
    (void)context;
    uintptr_t root = WORD(provider,AHV_JPEG_ROOT_OFFSET);
    void *task = CALL(AHV_CAMERA_CURRENT_TASK,void *(*)(void))();
    uintptr_t surface = METHOD(root,AHV_CAMERA_LOOKUP_SLOT,
        uintptr_t (*)(uintptr_t,uint32_t,void *))(root,id,task);
    if (!surface) return AHV_CAMERA_BRIDGE_ARGUMENT;
    *s = (AhvKernelJpegSurface){.surface=surface,
        .format=WORD(surface,AHV_CAMERA_FORMAT_OFFSET),
        .data={0,WORD(surface,AHV_CAMERA_BYTES_OFFSET),WORD(surface,AHV_CAMERA_WIDTH_OFFSET),
                 WORD(surface,AHV_CAMERA_HEIGHT_OFFSET),WORD(surface,AHV_CAMERA_STRIDE_OFFSET)}};
    int32_t rc = AHV_CAMERA_BRIDGE_ARGUMENT;
    if (writing) {
        if (s->format != 0x4a504547 || s->data.width != 512 || s->data.height != 600 ||
            s->data.stride != 2048 || s->data.bytes < 0x12c000 || s->data.bytes > 0x200000) goto failed;
    } else if ((s->format != AHV_JPEG_YUVS && s->format != AHV_JPEG_YUVF) ||
        !s->data.width || !s->data.height || s->data.width > 1600 || s->data.height > 1200 ||
        (s->data.width & 1) || s->data.stride < s->data.width*2 ||
        s->data.stride >= s->data.width*2+64 ||
        s->data.bytes < s->data.stride*s->data.height || s->data.bytes > 0x400000) goto failed;
    rc = METHOD(surface,AHV_CAMERA_LOCK_SLOT,int32_t (*)(uintptr_t,uint32_t,void *))(surface,1,0);
    if (rc) goto failed;
    s->ownership |= LOCKED;
    s->descriptor = METHOD(surface,AHV_CAMERA_DESCRIPTOR_SLOT,
        uintptr_t (*)(uintptr_t,void *))(surface,0);
    if (!s->descriptor || CALL(AHV_CAMERA_DESCRIPTOR_LENGTH,uint32_t (*)(uintptr_t))(
        s->descriptor) < s->data.bytes) { rc=AHV_CAMERA_BRIDGE_ARGUMENT; goto failed; }
    rc = METHOD(s->descriptor,AHV_CAMERA_PREPARE_SLOT,int32_t (*)(uintptr_t,uint32_t))(
        s->descriptor,AHV_CAMERA_DIRECTION);
    if (rc) goto failed;
    s->ownership |= PREPARED;
    s->mapping = CALL(AHV_CAMERA_DESCRIPTOR_MAP,uintptr_t (*)(uintptr_t,uint32_t))(s->descriptor,0);
    if (!s->mapping) { rc=AHV_CAMERA_BRIDGE_IO_ERROR; goto failed; }
    s->data.pixels = (volatile uint8_t *)CALL(AHV_CAMERA_MAPPING_ADDRESS,
        uintptr_t (*)(uintptr_t))(s->mapping);
    if (!s->data.pixels) { rc=AHV_CAMERA_BRIDGE_IO_ERROR; goto failed; }
    return 0;
failed:
    print("AppleHV kernel JPEG acquire: id=%u writing=%u error=%08x size=%ux%u bytes=%u\n",
        id,writing,(uint32_t)rc,s->data.width,s->data.height,(uint32_t)s->data.bytes);
    release(context,s);
    return rc;
}
static int32_t encode_action(void *owner, void *input, void *output, void *a, void *b)
{
    (void)a; (void)b;
    if (owner != provider || stopped) return AHV_CAMERA_BRIDGE_ABORTED;
    AhvKernelJpegIO io = {0,acquire,finish,release};
    int32_t rc = ahv_camera_kernel_jpeg_request(&io,input,40,output,40);
    print("AppleHV kernel JPEG encode: request=%u error=%08x bytes=%u\n",
        ++requests,(uint32_t)rc,output ? WORD(output,24) : 0);
    return rc;
}
static int32_t encode(void *owner, void *input, void *output)
{
    if (owner != provider || !gate) return AHV_CAMERA_BRIDGE_ARGUMENT;
    return METHOD(gate,AHV_CAMERA_RUN_ACTION_SLOT,
        int32_t (*)(void *,void *,void *,void *,void *,void *))(gate,encode_action,input,output,0,0);
}
static int32_t initialize(void *owner)
{
    return owner == provider && gate && !stopped ? 0 : AHV_CAMERA_BRIDGE_ABORTED;
}
static int32_t unsupported(void *owner)
{
    (void)owner; return AHV_CAMERA_BRIDGE_UNSUPPORTED;
}
static int32_t shutdown_action(void *owner, void *a, void *b, void *c, void *d)
{
    (void)owner; (void)a; (void)b; (void)c; (void)d;
    stopped=1; return 0;
}
int32_t ahv_camera_kernel_jpeg_shutdown(void)
{
    return gate ? METHOD(gate,AHV_CAMERA_RUN_ACTION_SLOT,
        int32_t (*)(void *,void *,void *,void *,void *,void *))(
            gate,shutdown_action,0,0,0,0) : 0;
}
static const struct { uintptr_t address, expected; void *replacement; } hooks[] = {
    {AHV_JPEG_DECODE_INIT_HOOK,AHV_JPEG_DECODE_INIT_ORIGINAL,unsupported},
    {AHV_JPEG_DECODE_HOOK,AHV_JPEG_DECODE_ORIGINAL,unsupported},
    {AHV_JPEG_ENCODE_INIT_HOOK,AHV_JPEG_ENCODE_INIT_ORIGINAL,initialize},
    {AHV_JPEG_ENCODE_HOOK,AHV_JPEG_ENCODE_ORIGINAL,encode}
};
void ahv_camera_kernel_jpeg_configure(AhvCameraPrint logger)
{
    print=logger;
    if (provider) return;
    void *loop=0, *root=0, *parent=0;
    int added=0, attached=0;
    for (unsigned i=0;i<sizeof(hooks)/sizeof(hooks[0]);++i)
        if (WORD(hooks[i].address,0) != hooks[i].expected) {
            print("AppleHV kernel JPEG install: rejected hook=%u\n",i); return;
        }
    void *existing=find_service("AppleJPEGDriver");
    if (existing) { release_object(existing); print("AppleHV kernel JPEG install: existing driver\n"); return; }
    if (!CALL(AHV_CAMERA_LOAD_KEXT,int (*)(const char *,int))("com.apple.driver.AppleJPEGDriver",0)) return;
    root=find_service("IOCoreSurfaceRoot");
    if (!root) goto failed;
    provider=CALL(AHV_CAMERA_ALLOCATE_CLASS,void *(*)(const char *))("AppleJPEGDriver");
    if (!provider || WORD(provider,0) != AHV_JPEG_PROVIDER_VTABLE ||
        WORD(WORD(provider,0),AHV_CAMERA_INIT_SLOT) != AHV_JPEG_INIT ||
        WORD(WORD(provider,0),0x1dc) != AHV_JPEG_GET_LOOP ||
        WORD(WORD(provider,0),0x250) != AHV_JPEG_NEW_CLIENT ||
        !METHOD(provider,AHV_CAMERA_INIT_SLOT,int (*)(void *,void *))(provider,0)) goto failed;
    /* Stock init creates a semaphore at +0x84. Keep it valid for stock free;
     * controller fields below it are ours and no controller start is called. */
    for (unsigned n=0x50;n<0x84;++n) ((uint8_t *)provider)[n]=0;
    loop=CALL(AHV_CAMERA_CREATE_LOOP,void *(*)(void))();
    if (!loop) goto failed;
    WORD(provider,AHV_JPEG_LOOP_OFFSET)=(uintptr_t)loop;
    WORD(provider,AHV_JPEG_ROOT_OFFSET)=(uintptr_t)root;
    gate=CALL(AHV_CAMERA_CREATE_GATE,void *(*)(void *,void *))(provider,0);
    if (!gate || METHOD(loop,AHV_CAMERA_ADD_EVENT_SLOT,int32_t (*)(void *,void *))(loop,gate)) goto failed;
    added=1;
    parent=CALL(AHV_CAMERA_PLATFORM,void *(*)(void))();
    if (!parent || !METHOD(provider,0x1d0,int (*)(void *,void *))(provider,parent)) goto failed;
    attached=1;
    CALL(AHV_JPEG_SET_NAME,void (*)(void *,const char *,void *))(provider,"AppleJPEGDriver",0);
    for (unsigned i=0;i<sizeof(hooks)/sizeof(hooks[0]);++i)
        WORD(hooks[i].address,0)=(uintptr_t)hooks[i].replacement;
    __asm__ volatile("dsb sy" ::: "memory");
    METHOD(provider,0x16c,void (*)(void *,uint32_t))(provider,0);
    print("AppleHV kernel JPEG install: published provider=%p root=%p gate=%p userland_words=0\n",
        provider,root,gate);
    return;
failed:
    if (attached) METHOD(provider,0x1d4,void (*)(void *,void *))(provider,parent);
    if (added) METHOD(loop,AHV_CAMERA_REMOVE_EVENT_SLOT,int32_t (*)(void *,void *))(loop,gate);
    if (loop) WORD(provider,AHV_JPEG_LOOP_OFFSET)=0;
    if (root && provider) WORD(provider,AHV_JPEG_ROOT_OFFSET)=0;
    release_object(gate); gate=0;
    release_object(loop); release_object(root); release_object(provider); provider=0;
    print("AppleHV kernel JPEG install: failed before publication\n");
}
