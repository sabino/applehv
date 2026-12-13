/* SPDX-License-Identifier: MIT */
/* Original stock-HID adapter. Only the new instance's vtable pointer changes;
 * Apple text, shared vtables, userland and code-signing checks are untouched. */
#include "sensor_native.h"
#include "a64_twi1.h"
#include "accel_lifecycle.h"
#include "sensor_abi.h" /* private numeric addresses and runtime CRC guards */

#define CALL(a,t) ((t)(uintptr_t)(a))
#define WORD(p,o) (*(uint32_t *)((uint8_t *)(p)+(o)))
#define METHOD(p,o,t) CALL(WORD((void *)(uintptr_t)WORD(p,0),(o)),t)
enum { IO_ERROR=(int32_t)0xe00002bcu, IO_ARGUMENT=(int32_t)0xe00002c2u,
       IO_UNSUPPORTED=(int32_t)0xe00002c7u, IO_NOT_READY=(int32_t)0xe00002d8u,
       IO_BUSY=(int32_t)0xe00002d5u };
static volatile uint32_t *regions[3];
static AhvSensorMapIO map_io;
static AhvSensorMapDevice map_device;
static AhvSensorPrint print;
static AhvTwi1 twi;
static AhvAccelLifecycle lifecycle;
static void *provider, *loop, *gate, *timer, *upstream, *platform_parent;
static uint32_t instance_table[AHV_SENSOR_VTABLE_BYTES/4];
static uint32_t parent_table[AHV_SENSOR_PARENT_VTABLE_BYTES/4];
static uint8_t gate_added,timer_added,published,attached,table_installed;
static uint8_t object_initialized,parent_initialized,parent_attached;

static uint32_t crc(const volatile uint8_t *p,uint32_t count)
{
    uint32_t value=~0u;
    for(uint32_t i=0;i<count;++i) {
        value^=p[i];
        for(unsigned b=0;b<8;++b)
            value=(value>>1)^((0u-(value&1u))&0xedb88320u);
    }
    return ~value;
}
static int live_metaclasses(void)
{
    uint32_t dictionary=*(const volatile uint32_t *)(uintptr_t)AHV_SENSOR_DICTIONARY_META;
    uint32_t number=*(const volatile uint32_t *)(uintptr_t)AHV_SENSOR_NUMBER_META;
    if(dictionary!=AHV_SENSOR_DICTIONARY_META_OBJECT ||
       number!=AHV_SENSOR_NUMBER_META_OBJECT) return 0;
    return *(const volatile uint32_t *)(uintptr_t)dictionary==AHV_SENSOR_DICTIONARY_META_VTABLE &&
           *(const volatile uint32_t *)(uintptr_t)number==AHV_SENSOR_NUMBER_META_VTABLE;
}
static int guards(void)
{
    for(unsigned i=0;i<sizeof(sensor_guards)/sizeof(sensor_guards[0]);++i)
        if(crc((const volatile uint8_t *)(uintptr_t)sensor_guards[i].address,
               sensor_guards[i].bytes)!=sensor_guards[i].crc32) return 0;
    return live_metaclasses() &&
           crc((const volatile uint8_t *)(uintptr_t)AHV_SENSOR_ACCELEROMETER_VTABLE,
               AHV_SENSOR_VTABLE_BYTES)==AHV_SENSOR_VTABLE_CRC32 &&
           crc((const volatile uint8_t *)(uintptr_t)AHV_SENSOR_PARENT_VTABLE,
               AHV_SENSOR_PARENT_VTABLE_BYTES)==AHV_SENSOR_PARENT_VTABLE_CRC32;
}
static void release(void *object)
{
    if(object) METHOD(object,AHV_SENSOR_RELEASE_SLOT,void (*)(void *))(object);
}
static volatile uint32_t *device_page(uint32_t physical)
{
    AhvSensorMapping mapped;
    if(ahv_sensor_map_page(map_io,map_device,physical,&mapped)) return 0;
    return (volatile uint32_t *)mapped.address;
}
static int mmio_read(void *context,unsigned region,uint32_t offset,uint32_t *out)
{
    (void)context;
    if(region>2 || !regions[region] || offset>=0x400 || (offset&3)) return IO_ARGUMENT;
    *out=regions[region][offset/4];return 0;
}
static int mmio_write(void *context,unsigned region,uint32_t offset,uint32_t value)
{
    (void)context;
    if(region>2 || !regions[region] || offset>=0x400 || (offset&3)) return IO_ARGUMENT;
    regions[region][offset/4]=value;
    __asm__ volatile("dsb sy" ::: "memory");return 0;
}
static uint64_t counter(void *context)
{
    uint32_t lo,hi;(void)context;
    __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(lo),"=r"(hi));
    return ((uint64_t)hi<<32)|lo;
}
static uint32_t enter(void *context)
{
    uint32_t psr;(void)context;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid i" : "=r"(psr) :: "memory");
    return psr;
}
static void leave(void *context,uint32_t psr)
{
    (void)context;
    __asm__ volatile("dsb sy\n\tmsr cpsr_c, %0" :: "r"(psr) : "memory");
}
typedef int (*Action)(void *,void *,void *,void *,void *);
static int run(Action action,void *a,void *b,void *c)
{
    if(!gate_added) return action(provider,a,b,c,0);
    return CALL(AHV_SENSOR_RUN_GATE,
        int (*)(void *,Action,void *,void *,void *,void *))(gate,action,a,b,c,0);
}
static int arm(void *context,uint32_t us)
{
    (void)context;
    if(!timer_added) return IO_NOT_READY;
    return CALL(AHV_SENSOR_ARM_TIMER,int (*)(void *,uint32_t))(timer,us);
}
static int cancel(void *context)
{
    (void)context;
    if(!timer) return IO_NOT_READY;
    /* run_gate and timer callbacks share this same workloop gate. A pending
     * callback cannot enter while cancellation/restoration is executing. */
    CALL(AHV_SENSOR_CANCEL_TIMER,void (*)(void *))(timer);return 0;
}
static int emit(void *context,const AhvAcceleration *a)
{
    (void)context;
    if(!published || lifecycle.shutting_down) return AHV_SENSOR_NOT_READY;
    uint64_t stamp;
    CALL(AHV_SENSOR_UPTIME,void (*)(uint64_t *))(&stamp);
    int32_t x=a->x,y=a->y,z=a->z;
    /* The inspected stock m68ap orientation property negates X. The physical
     * matrix is separate and must be calibrated before publication. */
    if(AHV_SENSOR_STOCK_ORIENTATION_FLAGS&1u) x=-x;
    CALL(AHV_SENSOR_DISPATCH_ACCELEROMETER,
        void (*)(void *,uint32_t,uint32_t,int32_t,int32_t,int32_t,uint32_t,uint32_t))(
            provider,(uint32_t)stamp,(uint32_t)(stamp>>32),x,y,z,0,0);
    return 0;
}
static void sync_fields(void)
{
    if(!provider) return;
    WORD(provider,AHV_SENSOR_OBJECT_INTERVAL_OFFSET)=lifecycle.interval_us;
    ((uint8_t *)provider)[AHV_SENSOR_OBJECT_ENABLED_OFFSET]=lifecycle.enabled;
}
static void tick(void *owner,void *sender)
{
    if(owner!=provider || sender!=timer) return;
    int rc=ahv_accel_poll(&lifecycle);sync_fields();
    if(rc && rc!=AHV_SENSOR_NOT_READY && print)
        print("AppleHV accelerometer poll: error=%d cleanup=%d pending=%u\n",
              rc,lifecycle.cleanup_error,twi.restore_mask);
}
static int initialize_action(void *owner,void *a,void *b,void *c,void *d)
{
    (void)a;(void)b;(void)c;(void)d;
    if(owner!=provider || !lifecycle.initialized || lifecycle.shutting_down) return IO_NOT_READY;
    AhvMpu6050Snapshot snapshot;
    return ahv_mpu6050_probe(&lifecycle.bus,&snapshot);
}
static int initialize(void *self)
{ return self==provider?run(initialize_action,0,0,0):IO_ARGUMENT; }
static int hardware_start(void *self,void *parent_instance)
{ return self==provider && parent_instance==upstream && upstream &&
         gate_added && timer_added && initialize(self)==0; }
static int enable_action(void *owner,void *a,void *b,void *c,void *d)
{
    (void)b;(void)c;(void)d;
    if(owner!=provider) return IO_ARGUMENT;
    int rc=ahv_accel_enable(&lifecycle,(int)(uintptr_t)a);sync_fields();return rc;
}
static int enable(void *self,uint8_t value)
{ return self==provider?run(enable_action,(void *)(uintptr_t)value,0,0):IO_ARGUMENT; }
static int sample_action(void *owner,void *x,void *y,void *z,void *d)
{
    (void)d;
    if(owner!=provider || !x || !y || !z || !lifecycle.enabled || lifecycle.shutting_down)
        return IO_NOT_READY;
    AhvAcceleration raw,mapped;
    int rc=ahv_mpu6050_sample(&lifecycle.bus,&lifecycle.sensor,&raw);
    if(!rc) rc=ahv_acceleration_map(&raw,lifecycle.axes,&mapped);
    if(!rc) { *(int32_t *)x=mapped.x;*(int32_t *)y=mapped.y;*(int32_t *)z=mapped.z; }
    return rc;
}
static int sample(void *self,int32_t *x,int32_t *y,int32_t *z)
{ return self==provider?run(sample_action,x,y,z):IO_ARGUMENT; }
static int interval_action(void *owner,void *a,void *b,void *c,void *d)
{
    (void)b;(void)c;(void)d;
    if(owner!=provider) return IO_ARGUMENT;
    int rc=ahv_accel_set_interval(&lifecycle,(uint32_t)(uintptr_t)a);sync_fields();
    if(!rc && !CALL(AHV_SENSOR_SET_PROPERTY_NUMBER,
        int (*)(void *,const char *,uint32_t,uint32_t,uint32_t))(
            provider,"ReportInterval",lifecycle.interval_us,0,32)) return IO_ERROR;
    return rc;
}
static int properties(void *self,void *object)
{
    if(self!=provider || lifecycle.shutting_down) return IO_NOT_READY;
    void *dict=CALL(AHV_SENSOR_DYNAMIC_CAST,void *(*)(void *,void *))(
        object,*(void **)(uintptr_t)AHV_SENSOR_DICTIONARY_META);
    if(!dict) return IO_ARGUMENT;
    void *shake=METHOD(dict,AHV_SENSOR_DICTIONARY_GET_SLOT,
        void *(*)(void *,const char *))(dict,"Shake");
    if(shake) return IO_UNSUPPORTED;
    void *value=METHOD(dict,AHV_SENSOR_DICTIONARY_GET_SLOT,
        void *(*)(void *,const char *))(dict,"ReportInterval");
    if(!value) return CALL(AHV_SENSOR_BASE_HID_PROPERTIES,int (*)(void *,void *))(self,object);
    void *number=CALL(AHV_SENSOR_DYNAMIC_CAST,void *(*)(void *,void *))(
        value,*(void **)(uintptr_t)AHV_SENSOR_NUMBER_META);
    if(!number) return IO_ARGUMENT;
    uint32_t us=METHOD(number,AHV_SENSOR_NUMBER_VALUE_SLOT,uint32_t (*)(void *))(number);
    int rc=run(interval_action,(void *)(uintptr_t)us,0,0);
    if(!rc) rc=CALL(AHV_SENSOR_BASE_HID_PROPERTIES,int (*)(void *,void *))(self,object);
    return rc;
}
static int open_client(void *self,void *client,uint32_t options,void *argument)
{
    if(self!=provider || lifecycle.shutting_down) return 0;
    int rc=CALL(AHV_SENSOR_BASE_HID_OPEN,int (*)(void *,void *,uint32_t,void *))(
        self,client,options,argument);
    if(rc && lifecycle.interval_us && enable(self,1)) {
        CALL(AHV_SENSOR_BASE_HID_CLOSE,void (*)(void *,void *,uint32_t))(self,client,options);
        return 0;
    }
    return rc;
}
static void close_client(void *self,void *client,uint32_t options)
{
    if(self!=provider) return;
    CALL(AHV_SENSOR_BASE_HID_CLOSE,void (*)(void *,void *,uint32_t))(self,client,options);
    if(!CALL(AHV_SENSOR_BASE_HID_IS_OPEN,int (*)(void *,void *))(self,0))
        (void)run(interval_action,0,0,0);
}
static int power_state(void *self,uint32_t state,void *what)
{
    (void)what;
    if(self!=provider || state>1) return IO_ARGUMENT;
    return enable(self,(uint8_t)(state && lifecycle.interval_us));
}
static int enabled(void *self) { return self==provider && lifecycle.enabled; }
static int no_shake(void *self) { (void)self;return 0; }
static int shake_enable(void *self,uint8_t on)
{ (void)self;return on?IO_UNSUPPORTED:0; }
static int shake_threshold(void *self,int32_t x,uint32_t period)
{ (void)self;(void)x;(void)period;return IO_UNSUPPORTED; }
static int read_interrupt(void *self,void *x,void *y,void *z)
{ (void)self;(void)x;(void)y;(void)z;return IO_UNSUPPORTED; }
static void *get_loop(void *self) {return self==provider || self==upstream?loop:0;}
static void *probe(void *self,void *parent_instance,int32_t *score)
{ (void)score;return self==provider && parent_instance==upstream && upstream &&
                   !initialize(self)?self:0; }
static int shutdown_action(void *owner,void *a,void *b,void *c,void *d)
{
    (void)a;(void)b;(void)c;(void)d;
    if(owner!=provider) return IO_ARGUMENT;
    int rc=lifecycle.initialized?ahv_accel_shutdown(&lifecycle):0;
    sync_fields();return rc;
}
int ahv_sensor_shutdown(void)
{
    int rc=run(shutdown_action,0,0,0);
    if(!rc && !lifecycle.sensor.restore_mask && !lifecycle.timer_pending && twi.io.enter)
        rc=ahv_twi1_stop(&twi);
    if(print && rc) print("AppleHV accelerometer shutdown: error=%d sensor=%u twi=%u\n",
                         rc,lifecycle.sensor.restore_mask,twi.restore_mask);
    return rc;
}
static void hardware_stop(void *self,void *upstream)
{ (void)upstream;if(self==provider) (void)ahv_sensor_shutdown(); }
static void system_shutdown(void *self,uint32_t event)
{
    if(self==provider) (void)ahv_sensor_shutdown();
    CALL(AHV_SENSOR_SYSTEM_SHUTDOWN,void (*)(void *,uint32_t))(self,event);
}
static int teardown(void)
{
    int rc=ahv_sensor_shutdown();if(rc) return rc;
    if(timer_added) {
        rc=CALL(AHV_SENSOR_REMOVE_EVENT,int (*)(void *,void *))(loop,timer);
        if(rc) return rc;
        timer_added=0;
    }
    if(gate_added) {
        rc=CALL(AHV_SENSOR_REMOVE_EVENT,int (*)(void *,void *))(loop,gate);
        if(rc) return rc;
        gate_added=0;
    }
    release(timer);timer=0;release(gate);gate=0;release(loop);loop=0;
    if(provider) {
        WORD(provider,AHV_SENSOR_OBJECT_TIMER_OFFSET)=0;
        WORD(provider,AHV_SENSOR_OBJECT_GATE_OFFSET)=0;
        WORD(provider,AHV_SENSOR_OBJECT_LOOP_OFFSET)=0;
    }
    return 0;
}
static void free_service(void *self)
{
    if(self!=provider || teardown()) return; /* preserve a failed cleanup */
    CALL(AHV_SENSOR_BASE_HID_FREE,void (*)(void *))(self);
}
static const struct {uint32_t slot,expected;uintptr_t callback;} hooks[] = {
    {AHV_SENSOR_HARDWARE_START_SLOT,AHV_SENSOR_HARDWARE_START,(uintptr_t)hardware_start},
    {AHV_SENSOR_HARDWARE_STOP_SLOT,AHV_SENSOR_HARDWARE_STOP,(uintptr_t)hardware_stop},
    {AHV_SENSOR_HARDWARE_INIT_SLOT,AHV_SENSOR_HARDWARE_INIT,(uintptr_t)initialize},
    {AHV_SENSOR_SENSOR_ENABLE_SLOT,AHV_SENSOR_SENSOR_ENABLE,(uintptr_t)enable},
    {AHV_SENSOR_SAMPLE_SLOT,AHV_SENSOR_SAMPLE,(uintptr_t)sample},
    {AHV_SENSOR_SET_PROPERTIES_SLOT,AHV_SENSOR_SET_PROPERTIES,(uintptr_t)properties},
    {AHV_SENSOR_OPEN_SLOT,AHV_SENSOR_OPEN,(uintptr_t)open_client},
    {AHV_SENSOR_CLOSE_SLOT,AHV_SENSOR_CLOSE,(uintptr_t)close_client},
    {AHV_SENSOR_SET_POWER_STATE_SLOT,AHV_SENSOR_SET_POWER_STATE,(uintptr_t)power_state},
    {AHV_SENSOR_ENABLED_SLOT,AHV_SENSOR_ENABLED,(uintptr_t)enabled},
    {AHV_SENSOR_SUPPORTS_SHAKE_SLOT,AHV_SENSOR_SUPPORTS_SHAKE,(uintptr_t)no_shake},
    {AHV_SENSOR_SHAKE_ENABLE_SLOT,AHV_SENSOR_SHAKE_ENABLE,(uintptr_t)shake_enable},
    {AHV_SENSOR_SHAKE_THRESHOLD_SLOT,AHV_SENSOR_SHAKE_THRESHOLD,(uintptr_t)shake_threshold},
    {AHV_SENSOR_READ_INTERRUPT_SLOT,AHV_SENSOR_READ_INTERRUPT,(uintptr_t)read_interrupt},
    {AHV_SENSOR_GET_WORKLOOP_SLOT,AHV_SENSOR_GET_WORKLOOP,(uintptr_t)get_loop},
    {AHV_SENSOR_PROBE_SLOT,AHV_SENSOR_PROBE,(uintptr_t)probe},
    {AHV_SENSOR_SYSTEM_SHUTDOWN_SLOT,AHV_SENSOR_SYSTEM_SHUTDOWN,(uintptr_t)system_shutdown},
    {AHV_SENSOR_FREE_SLOT,AHV_SENSOR_FREE,(uintptr_t)free_service},
};

int ahv_sensor_prepare(AhvSensorMapIO mapper,AhvSensorMapDevice device_mapper,
                        AhvSensorPrint logger,const int8_t axes[9])
{
    if(!mapper || !device_mapper || !logger || !axes) return IO_ARGUMENT;
    if(provider || twi.restore_mask || lifecycle.initialized) return IO_BUSY;
    print=logger;map_io=mapper;map_device=device_mapper;
    if(!guards()) { print("AppleHV accelerometer: rejected ABI guard\n");return IO_ARGUMENT; }
    uint32_t hz;
    __asm__ volatile("mrc p15, 0, %0, c14, c0, 0" : "=r"(hz));
    if(hz!=24000000u) return IO_NOT_READY;
    regions[AHV_TWI1_CCU]=device_page(0x01c20000);
    if(!regions[0]) return IO_NOT_READY;
    regions[AHV_TWI1_PIO]=regions[0]+0x800/4;
    regions[AHV_TWI1_CONTROLLER]=device_page(0x01c2b000);
    if(!regions[2]) return IO_NOT_READY;
    AhvTwi1IO io={0,mmio_read,mmio_write,counter,enter,leave,120000};
    int rc=ahv_twi1_start(&twi,&io);if(rc) return rc;
    AhvSensorBus bus=ahv_twi1_sensor_bus(&twi);
    AhvAccelCallbacks callbacks={0,arm,cancel,emit};
    rc=ahv_accel_init(&lifecycle,&bus,&callbacks,axes,24000);
    if(rc) goto failed;
    if(!CALL(AHV_SENSOR_LOAD_KEXT,int (*)(const char *))(
            "com.apple.driver.AppleEmbeddedAccelerometer")) {rc=IO_NOT_READY;goto failed;}
    if(!live_metaclasses()) {rc=IO_ARGUMENT;goto failed;}
    provider=CALL(AHV_SENSOR_ACCELEROMETER_FACTORY,void *(*)(void))();
    if(!provider || WORD(provider,0)!=AHV_SENSOR_ACCELEROMETER_VTABLE) {
        rc=IO_NOT_READY;goto failed;
    }
    if(!CALL(AHV_SENSOR_SERVICE_INIT,int (*)(void *,void *))(provider,0)) {
        rc=IO_NOT_READY;goto failed;
    }
    object_initialized=1;
    for(unsigned i=0x70;i<AHV_SENSOR_OBJECT_BYTES;++i) ((uint8_t *)provider)[i]=0;
    for(unsigned i=0;i<AHV_SENSOR_VTABLE_BYTES/4;++i)
        instance_table[i]=((const uint32_t *)(uintptr_t)AHV_SENSOR_ACCELEROMETER_VTABLE)[i];
    for(unsigned i=0;i<sizeof(hooks)/sizeof(hooks[0]);++i) {
        if(instance_table[hooks[i].slot/4]!=hooks[i].expected) {rc=IO_ARGUMENT;goto failed;}
        instance_table[hooks[i].slot/4]=(uint32_t)hooks[i].callback;
    }
    WORD(provider,0)=(uintptr_t)instance_table;table_installed=1;
    loop=CALL(AHV_SENSOR_CREATE_LOOP,void *(*)(void))();
    if(!loop) {rc=IO_NOT_READY;goto failed;}
    WORD(provider,AHV_SENSOR_OBJECT_LOOP_OFFSET)=(uintptr_t)loop;
    /* Stock HID start requires a provider workloop. A plain original
     * IOService parent supplies ours without masquerading as AppleARMIIC. */
    upstream=CALL(AHV_SENSOR_ALLOCATE_CLASS,void *(*)(const char *))("IOService");
    if(!upstream || WORD(upstream,0)!=AHV_SENSOR_PARENT_VTABLE ||
       !CALL(AHV_SENSOR_PARENT_INIT,int (*)(void *,void *))(upstream,0)) {
        rc=IO_NOT_READY;goto failed;
    }
    parent_initialized=1;
    for(unsigned i=0;i<AHV_SENSOR_PARENT_VTABLE_BYTES/4;++i)
        parent_table[i]=((const uint32_t *)(uintptr_t)AHV_SENSOR_PARENT_VTABLE)[i];
    if(parent_table[AHV_SENSOR_PARENT_GET_WORKLOOP_SLOT/4]!=AHV_SENSOR_PARENT_GET_WORKLOOP) {
        rc=IO_ARGUMENT;goto failed;
    }
    parent_table[AHV_SENSOR_PARENT_GET_WORKLOOP_SLOT/4]=(uintptr_t)get_loop;
    WORD(upstream,0)=(uintptr_t)parent_table;
    gate=CALL(AHV_SENSOR_CREATE_GATE,void *(*)(void *,void *))(provider,0);
    if(!gate) {rc=IO_NOT_READY;goto failed;}
    rc=CALL(AHV_SENSOR_ADD_EVENT,int (*)(void *,void *))(loop,gate);
    if(rc) goto failed;
    gate_added=1;WORD(provider,AHV_SENSOR_OBJECT_GATE_OFFSET)=(uintptr_t)gate;
    timer=CALL(AHV_SENSOR_CREATE_TIMER,void *(*)(void *,void (*)(void *,void *)))(provider,tick);
    if(!timer) {rc=IO_NOT_READY;goto failed;}
    rc=CALL(AHV_SENSOR_ADD_EVENT,int (*)(void *,void *))(loop,timer);
    if(rc) goto failed;
    timer_added=1;WORD(provider,AHV_SENSOR_OBJECT_TIMER_OFFSET)=(uintptr_t)timer;
    WORD(provider,AHV_SENSOR_OBJECT_ORIENTATION_OFFSET)=AHV_SENSOR_STOCK_ORIENTATION_FLAGS;
    if(!CALL(AHV_SENSOR_SET_PROPERTY_STRING,int (*)(void *,const char *,const char *))(
        provider,"IOUserClientClass","IOHIDEventServiceUserClient")) {rc=IO_ERROR;goto failed;}
    print("AppleHV accelerometer prepared: MPU identity=68 unpublished=1\n");return 0;
failed:
    {
        int cleanup=teardown();
        if(!cleanup && provider && object_initialized) {release(provider);provider=0;}
        if(!cleanup && upstream && parent_initialized) {release(upstream);upstream=0;}
        print("AppleHV accelerometer prepare failed: error=%d cleanup=%d sensor=%u twi=%u\n",
              rc,cleanup,lifecycle.sensor.restore_mask,twi.restore_mask);
    }
    return rc;
}

int ahv_sensor_publish(void)
{
    /* This is intentionally disabled in the tracked profile, regardless of
     * successful protocol fixtures/cross-build. Parent review and physical
     * axes are required before making the stock service visible. */
    if(!AHV_SENSOR_NATIVE_PROVIDER_READY) return IO_UNSUPPORTED;
    if(!provider || !table_installed || published || lifecycle.shutting_down) return IO_NOT_READY;
    platform_parent=CALL(AHV_SENSOR_PLATFORM,void *(*)(void))();
    if(!platform_parent || !upstream ||
       !METHOD(upstream,AHV_SENSOR_ATTACH_SLOT,int (*)(void *,void *))(upstream,platform_parent))
        return IO_NOT_READY;
    parent_attached=1;
    if(!CALL(AHV_SENSOR_PARENT_START,int (*)(void *,void *))(upstream,platform_parent) ||
       !METHOD(provider,AHV_SENSOR_ATTACH_SLOT,int (*)(void *,void *))(provider,upstream)) {
        METHOD(upstream,AHV_SENSOR_DETACH_SLOT,void (*)(void *,void *))(upstream,platform_parent);
        parent_attached=0;return IO_NOT_READY;
    }
    attached=1;
    /* Stock start publishes after calling the replaced hardware-start. */
    published=1;
    if(!CALL(AHV_SENSOR_SERVICE_START,int (*)(void *,void *))(provider,upstream)) {
        published=0;
        (void)ahv_sensor_shutdown();
        METHOD(provider,AHV_SENSOR_DETACH_SLOT,void (*)(void *,void *))(provider,upstream);
        METHOD(upstream,AHV_SENSOR_DETACH_SLOT,void (*)(void *,void *))(upstream,platform_parent);
        attached=0;parent_attached=0;return IO_ERROR;
    }
    return 0;
}
int ahv_sensor_dispose(void)
{
    if(published || attached || parent_attached) return IO_BUSY;
    int rc=teardown();if(rc) return rc;
    if(provider) {
        /* A partially failed stock init may lack its required expansion data;
         * do not call the stock free routine on that incomplete object. */
        if(!object_initialized) return IO_NOT_READY;
        release(provider);provider=0;
    }
    if(upstream) {
        if(!parent_initialized) return IO_NOT_READY;
        release(upstream);upstream=0;
    }
    object_initialized=0;parent_initialized=0;
    table_installed=0;
    uint8_t *p=(uint8_t *)&lifecycle;
    for(unsigned i=0;i<sizeof(lifecycle);++i) p[i]=0;
    return 0;
}
