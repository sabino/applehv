/* SPDX-License-Identifier: MIT */
/* Original per-instance adapter to the exact base ABI. Its allocation is the
 * base's exact 0x110 size with the stock metaclass, constructor and deleter.
 * This does not construct a Synopsys device or register a new metaclass.
 * Publication, function matching and all hardware accesses remain disabled. */
#include "native_probe.h"
#include "lifecycle.h"
#include "usb_abi.h"
#define CALL(a,t) ((t)(uintptr_t)(a))
#define WORD(p,o) (*(uint32_t *)((uint8_t *)(p)+(o)))
#define METHOD(p,o,t) CALL(WORD((void *)(uintptr_t)WORD(p,0),(o)),t)
static AhvUsbLifecycle state;
static AhvUsbPrint print;
static AhvUsbProbeReport report;
static uint32_t table[AHV_USB_VTABLE_BYTES/4];
static void *native_object,*native_loop;
static uint32_t crc(const volatile uint8_t *p,uint32_t n)
{
    uint32_t v=~0u;
    while(n--) {v^=*p++;for(unsigned b=0;b<8;++b)v=(v>>1)^((0u-(v&1u))&0xedb88320u);}
    return ~v;
}
static int guards(void)
{
    for(unsigned i=0;i<sizeof(usb_guards)/sizeof(usb_guards[0]);++i)
        if(crc((const volatile uint8_t *)(uintptr_t)usb_guards[i].address,
               usb_guards[i].bytes)!=usb_guards[i].crc32)return 0;
    return crc((const volatile uint8_t *)(uintptr_t)AHV_USB_CONTROLLER_VTABLE,
               AHV_USB_VTABLE_BYTES)==AHV_USB_VTABLE_CRC32;
}
static void deleting(void *object)
{
    if(object==native_object) {++report.deleted;native_object=0;}
    CALL(AHV_USB_DELETING_DESTRUCTOR,void (*)(void *))(object);
}
static void *get_loop(void *object) {return object==native_object?native_loop:0;}
static int unsupported(void *object,...)
{ (void)object;return (int32_t)0xe00002c7u; }
static uint32_t disconnected(void *object)
{ (void)object;return UINT32_MAX; }
static void disabled_prepare(void *object,void *configuration)
{ (void)object;(void)configuration;if(print)print("AppleHV USB: unpublished prepare rejected\n"); }
static void disabled_power(void *object,uint8_t code,uint32_t value)
{ (void)object;(void)code;(void)value;if(print)print("AppleHV USB: unpublished power demand rejected\n"); }
static int native_start(void *object,void *parent)
{
    if(object!=native_object || parent!=state.parent || !native_loop ||
       !WORD(object,AHV_USB_GATE_OFFSET))return 0;
    return CALL(AHV_USB_SERVICE_START,int (*)(void *,void *))(object,parent);
}
static void native_stop(void *object,void *parent)
{ if(object==native_object)CALL(AHV_USB_SERVICE_STOP,void (*)(void *,void *))(object,parent); }
static void *allocate(void *context)
{
    (void)context;
    void *object=CALL(AHV_USB_ALLOCATE_OBJECT,void *(*)(uint32_t))(AHV_USB_OBJECT_BYTES);
    if(!object)return 0;
    CALL(AHV_USB_CONSTRUCTOR,void (*)(void *,void *))(
        object,(void *)(uintptr_t)AHV_USB_CONTROLLER_META);
    CALL(AHV_USB_INSTANCE_CONSTRUCTED,void (*)(void *))(
        (void *)(uintptr_t)AHV_USB_CONTROLLER_META);
    native_object=object;++report.constructed;
    for(unsigned i=0;i<AHV_USB_VTABLE_BYTES/4;++i)
        table[i]=((const uint32_t *)(uintptr_t)AHV_USB_CONTROLLER_VTABLE)[i];
    table[AHV_USB_DELETING_DESTRUCTOR_SLOT/4]=(uintptr_t)deleting;
    WORD(object,0)=(uintptr_t)table;
    return object;
}
static int initialize(void *context,void *object)
{ (void)context;return CALL(AHV_USB_SERVICE_INIT,int (*)(void *,void *))(object,0); }
static void *create_loop(void *context)
{ (void)context;return CALL(AHV_USB_CREATE_LOOP,void *(*)(void))(); }
static int install(void *context,void *object,void *loop)
{
    (void)context;if(object!=native_object || !loop)return 0;
    native_loop=loop;
    table[AHV_USB_GET_LOOP_SLOT/4]=(uintptr_t)get_loop;
    table[AHV_USB_START_SLOT/4]=(uintptr_t)native_start;
    table[AHV_USB_STOP_SLOT/4]=(uintptr_t)native_stop;
    for(unsigned slot=AHV_USB_HARDWARE_FIRST_SLOT;slot<=AHV_USB_HARDWARE_LAST_SLOT;slot+=4)
        table[slot/4]=(uintptr_t)unsupported;
    table[0x36c/4]=(uintptr_t)disconnected;
    table[0x374/4]=(uintptr_t)disabled_prepare;
    table[0x380/4]=(uintptr_t)disabled_power;
    return 1;
}
static void *create_gate(void *context,void *object)
{
    (void)context;
    void *gate=CALL(AHV_USB_CREATE_GATE,void *(*)(void *,void *))(object,0);
    if(gate)WORD(object,AHV_USB_GATE_OFFSET)=(uintptr_t)gate;
    return gate;
}
static int add(void *context,void *loop,void *gate)
{ (void)context;return CALL(AHV_USB_ADD_EVENT,int (*)(void *,void *))(loop,gate); }
static int remove_event(void *context,void *loop,void *gate)
{ (void)context;return CALL(AHV_USB_REMOVE_EVENT,int (*)(void *,void *))(loop,gate); }
static int attach(void *context,void *object,void *parent)
{ (void)context;return CALL(AHV_USB_SERVICE_ATTACH,int (*)(void *,void *))(object,parent); }
static void detach(void *context,void *object,void *parent)
{ (void)context;CALL(AHV_USB_SERVICE_DETACH,void (*)(void *,void *))(object,parent); }
static int start(void *context,void *object,void *parent)
{ (void)context;return native_start(object,parent); }
static void stop(void *context,void *object,void *parent)
{ (void)context;native_stop(object,parent); }
static void clear(void *context,void *object)
{ (void)context;WORD(object,AHV_USB_GATE_OFFSET)=0;native_loop=0; }
static void release(void *context,void *object)
{ (void)context;METHOD(object,AHV_USB_RELEASE_SLOT,void (*)(void *))(object); }
int ahv_usb_probe_cleanup(void)
{
    int rc=ahv_usb_lifecycle_owned(&state)?ahv_usb_lifecycle_dispose(&state):0;
    report.cleanup_error=rc;report.owned=ahv_usb_lifecycle_owned(&state);return rc;
}
const AhvUsbProbeReport *ahv_usb_probe_report(void) {return &report;}
int ahv_usb_lifecycle_probe(AhvUsbPrint logger,unsigned cycles)
{
    if(!logger || !cycles || cycles>10)return AHV_USB_ARGUMENT;
    if(ahv_usb_lifecycle_owned(&state))return AHV_USB_BUSY;
    uint32_t psr;
    __asm__ volatile("mrs %0,cpsr" : "=r"(psr));
    if(psr&0x80u)return AHV_USB_NOT_READY;
    print=logger;report=(AhvUsbProbeReport){.abi_version=1,.bytes=sizeof(report)};
    if(!guards()) {print("AppleHV USB probe: ABI guard rejected\n");return AHV_USB_ARGUMENT;}
    if(!CALL(AHV_USB_LOAD_KEXT,int (*)(const char *))("com.apple.iokit.IOUSBDeviceFamily"))
        return AHV_USB_NOT_READY;
    void *parent=CALL(AHV_USB_PLATFORM,void *(*)(void))();
    if(!parent)return AHV_USB_NOT_READY;
    void *meta=(void *)(uintptr_t)AHV_USB_CONTROLLER_META;
    if(WORD(meta,0)!=AHV_USB_CONTROLLER_META_VTABLE) {
        report.error=AHV_USB_NOT_READY;
        print("AppleHV USB probe: live metaclass vptr rejected\n");
        return report.error;
    }
    report.meta_before=CALL(AHV_USB_INSTANCE_COUNT,uint32_t (*)(void *))(meta);
    AhvUsbLifecycleOps ops={0,allocate,initialize,create_loop,install,create_gate,
        add,remove_event,attach,detach,start,stop,clear,release};
    for(unsigned i=0;i<cycles;++i) {
        int rc=ahv_usb_lifecycle_prepare(&state,&ops,parent);
        if(!rc && CALL(AHV_USB_DYNAMIC_CAST,void *(*)(void *,void *))(state.object,meta)!=state.object)
            rc=AHV_USB_IO;
        if(!rc && get_loop(state.object)!=state.loop)rc=AHV_USB_IO;
        if(!rc && CALL(AHV_USB_INSTANCE_COUNT,uint32_t (*)(void *))(meta)!=report.meta_before+1)
            rc=AHV_USB_IO;
        int cleanup=ahv_usb_probe_cleanup();
        if(rc || cleanup) {report.error=rc?rc:cleanup;break;}
        report.meta_after=CALL(AHV_USB_INSTANCE_COUNT,uint32_t (*)(void *))(meta);
        if(report.meta_after!=report.meta_before || report.constructed!=report.deleted) {
            report.error=AHV_USB_IO;break;
        }
        ++report.cycles;
        print("AppleHV USB lifecycle: cycle=%u ctor=%u delete=%u meta=%u/%u owned=%u published=0 hardware=0\n",
              report.cycles,report.constructed,report.deleted,report.meta_before,report.meta_after,report.owned);
    }
    return report.error;
}
