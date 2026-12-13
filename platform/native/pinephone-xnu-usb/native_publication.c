/* SPDX-License-Identifier: MIT */
/* Original adapter to the hash-guarded 7E18 family. Numeric contracts are in
 * docs/drafts/7e18-usb-{controller,publication}-abi.md. No stock hardware leaf,
 * Apple userland text, or guessed OSObject implementation is used. */
#include "native_publication.h"
#include "stock_status.h"
#include "usb_abi.h"
#define CALL(a,t) ((t)(uintptr_t)(a))
#define WORD(p,o) (*(uint32_t *)((uint8_t *)(p)+(o)))
#define BYTE(p,o) (*((uint8_t *)(p)+(o)))
#define METHOD(p,o,t) CALL(WORD((void *)(uintptr_t)WORD(p,0),(o)),t)
enum { ERROR=0xe00002bcu, ARGUMENT=0xe00002c2u, UNSUPPORTED=0xe00002c7u,
       NOT_READY=0xe00002d8u, ABORTED=0xe0004050u };
static AhvUsbController controller;
static AhvUsbPublicationReport report;
static AhvUsbPrint print;
#if defined(AHV_USB_RECEIVE_EVIDENCE) && AHV_USB_RECEIVE_EVIDENCE == 1
static AhvUsbReceiveEvidence receive_evidence;
const AhvUsbReceiveEvidence *ahv_usb_native_receive_evidence_freeze(void)
{ahv_usb_receive_freeze(&receive_evidence);return &receive_evidence;}
#endif
#if !defined(AHV_USB_TRIAL_QUIET) || AHV_USB_TRIAL_QUIET != 1
static unsigned submit_diagnostics;
#endif
static void *object,*loop,*parent,*description,*plan_interfaces;
static uint32_t table[AHV_USB_VTABLE_BYTES/4];
static uint8_t descriptor[1024];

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
static int thread_context(void)
{
    uint32_t psr;__asm__ volatile("mrs %0,cpsr" : "=r"(psr));
    return !(psr&0x80u) && !CALL(AHV_USB_AT_INTERRUPT_CONTEXT,int (*)(void))();
}
static int native_pointer(const void *p)
{return (uintptr_t)p>=0xc0000000u && !((uintptr_t)p&3u);}
static uint32_t ioreturn(int rc)
{return ahv_usb_stock_status(rc);}
static void release(void *p)
{if(p)METHOD(p,AHV_USB_RELEASE_SLOT,void (*)(void *))(p);}
static unsigned array_count(void *a)
{return a?CALL(AHV_USB_ARRAY_COUNT,uint32_t (*)(void *))(a):0;}
static void *array_get(void *a,unsigned i)
{return a?CALL(AHV_USB_ARRAY_GET,void *(*)(void *,uint32_t))(a,i):0;}
static void *get_loop(void *receiver)
{return receiver==object?loop:0;}
static void deleting(void *receiver)
{
    /* Published instances intentionally retain their creator reference. */
    if(receiver==object) {object=0;report.owned=0;}
    CALL(AHV_USB_DELETING_DESTRUCTOR,void (*)(void *))(receiver);
}
static uint32_t memory_length(void *context,void *request)
{
    (void)context;void *md=(void *)(uintptr_t)WORD(request,4);
    return native_pointer(md)?METHOD(md,0x80,uint32_t (*)(void *))(md):0;
}
static int memory_prepare(void *context,void *request)
{
    (void)context;void *md=(void *)(uintptr_t)WORD(request,4);
    if(!native_pointer(md))return AHV_USB_ARGUMENT;
    int rc=METHOD(md,0x9c,int (*)(void *,uint32_t))(md,0);
    if(!rc)WORD(request,0x20)=0;
#if defined(AHV_USB_RECEIVE_EVIDENCE) && AHV_USB_RECEIVE_EVIDENCE == 1
    if(!rc)ahv_usb_receive_prepare(&receive_evidence,(uintptr_t)request,
                                  WORD(request,0)&0xffu,WORD(request,0x1c));
#endif
    return rc;
}
static uint32_t memory_read(void *context,void *request,uint32_t offset,void *bytes,uint32_t n)
{
    (void)context;void *md=(void *)(uintptr_t)WORD(request,4);
    return METHOD(md,0x8c,uint32_t (*)(void *,uint32_t,void *,uint32_t))(md,offset,bytes,n);
}
static uint32_t memory_write(void *context,void *request,uint32_t offset,const void *bytes,uint32_t n)
{
    (void)context;void *md=(void *)(uintptr_t)WORD(request,4);
    uint32_t copied=METHOD(md,0x90,uint32_t (*)(void *,uint32_t,const void *,uint32_t))(md,offset,bytes,n);
#if defined(AHV_USB_RECEIVE_EVIDENCE) && AHV_USB_RECEIVE_EVIDENCE == 1
    if((WORD(request,0)&0xffu)==2) {
        ahv_usb_receive_write(&receive_evidence,(uintptr_t)request,offset,bytes,n,copied);
#if defined(AHV_USB_RECEIVE_READBACK) && AHV_USB_RECEIVE_READBACK == 1
        if(n && n<=64 && copied==n &&
           ahv_usb_receive_readback_wanted(&receive_evidence,(uintptr_t)request)) {
            uint8_t observed[64];
            uint32_t read=METHOD(md,0x8c,uint32_t (*)(void *,uint32_t,void *,uint32_t))(
                md,offset,observed,n);
            ahv_usb_receive_readback(&receive_evidence,(uintptr_t)request,bytes,observed,n,read);
        }
#endif
    }
#endif
    return copied;
}
static void memory_complete(void *context,void *request,int status,uint32_t actual)
{
    (void)context;++report.callback_active;
    void *md=(void *)(uintptr_t)WORD(request,4);
    WORD(request,0x20)=actual;
    int synchronize_rc=0;
    if(!(WORD(request,0)&0x80u)) {
        int rc=METHOD(md,0x5c,int (*)(void *,uint32_t,uint32_t,uint32_t))(
            md,1,0,WORD(request,0x1c));
        synchronize_rc=rc;
        if(!status && rc)status=rc;
    }
    int rc=METHOD(md,0xa0,int (*)(void *,uint32_t))(md,0);
    if(!status && rc)status=rc;
#if defined(AHV_USB_RECEIVE_EVIDENCE) && AHV_USB_RECEIVE_EVIDENCE == 1
    if((WORD(request,0)&0xffu)==2)
        ahv_usb_receive_complete(&receive_evidence,(uintptr_t)request,actual,status,synchronize_rc,rc);
#else
    (void)synchronize_rc;
#endif
    WORD(request,0x10)=ioreturn(status);
    ++report.completions;report.actual_bytes+=actual;
    /* The family calls the stored interworking callback and frees async
     * requests. Do not read request or descriptor after this call. */
    CALL(AHV_USB_FAMILY_COMPLETE,void (*)(void *,void *))(object,request);
    --report.callback_active;
}
static int hook_connect(void *receiver,uint8_t on)
{return (int)ioreturn(receiver==object?ahv_usb_controller_connect(&controller,on!=0):AHV_USB_ARGUMENT);}
static int hook_command(void *receiver,void *command,void *parameter)
{(void)receiver;(void)command;(void)parameter;return (int)0xe0000001u;}
static int hook_accessory(void *receiver)
{(void)receiver;return 0;}
static void hook_stall(void *receiver,uint8_t ep,uint8_t on)
{if(receiver==object)(void)ahv_usb_controller_stall(&controller,ep,on!=0);}
static void hook_abort(void *receiver,uint8_t ep)
{
    if(receiver==object) {
        int rc=ahv_usb_controller_abort(&controller,ep,AHV_USB_CANCELLED);
#if !defined(AHV_USB_TRIAL_QUIET) || AHV_USB_TRIAL_QUIET != 1
        if(print && !(ep&0x7fu))print("AppleHV USB control abort: endpoint=%02x rc=%d plan=%u descriptors=%u\n",
            ep,rc,controller.planned,controller.descriptors_ready);
#else
        (void)rc; /* Real cancellation and its report remain unchanged. */
#endif
    }
}
static int hook_submit(void *receiver,void *request)
{
    if(receiver!=object || !native_pointer(request) || BYTE(request,0x18) ||
       BYTE(request,0x19)>1 || WORD(request,0)>0xffu)return (int)ARGUMENT;
    /* Stock timeout units are milliseconds; native scheduler expiry is still
     * unsupported. Never accept and
     * silently discard a family's requested timeout. The first Mux/PTP scope
     * uses zero-timeout requests; nonzero is an honest immediate rejection. */
    if(WORD(request,0x14))return (int)UNSUPPORTED;
    int rc=ahv_usb_controller_submit(&controller,(uint8_t)WORD(request,0),request,
        WORD(request,0x1c),0,0);
    if(!rc)++report.submissions;
#if !defined(AHV_USB_TRIAL_QUIET) || AHV_USB_TRIAL_QUIET != 1
    if(print && !(WORD(request,0)&0x7fu) && submit_diagnostics++<8)
        print("AppleHV USB control submit: ep=%02x requested=%u timeout=%u rc=%d status=%08x\n",
            WORD(request,0),WORD(request,0x1c),WORD(request,0x14),rc,ioreturn(rc));
#endif
    return (int)ioreturn(rc);
}
static int hook_stage(void *receiver,uint32_t address)
{return (int)ioreturn(receiver==object && address<=127?
    ahv_usb_controller_stage_address(&controller,(uint8_t)address):AHV_USB_ARGUMENT);}
static int hook_apply(void *receiver,uint32_t address)
{return (int)ioreturn(receiver==object && address<=127?
    ahv_usb_controller_apply_address(&controller,(uint8_t)address):AHV_USB_ARGUMENT);}
static int hook_speed(void *receiver)
{
    if(receiver!=object)return -1;
    int speed=controller.transport.speed(controller.transport.context);
    return speed==1?1:-1;
}
static int inspect_interfaces(void *interfaces,AhvUsbPipePlan *plan)
{
    if(!interfaces || array_count(interfaces)!=2)return AHV_USB_UNSUPPORTED;
    unsigned at=0;
    for(unsigned i=0;i<2;++i) {
        void *interface=array_get(interfaces,i);
        if(!interface || CALL(AHV_USB_INTERFACE_ALTERNATES,uint32_t (*)(void *))(interface)!=1)
            return AHV_USB_UNSUPPORTED;
        unsigned pipes=CALL(AHV_USB_INTERFACE_PIPE_COUNT,uint32_t (*)(void *,uint8_t))(interface,0);
        unsigned cls=CALL(AHV_USB_INTERFACE_CLASS,uint32_t (*)(void *,uint8_t))(interface,0);
        unsigned sub=CALL(AHV_USB_INTERFACE_SUBCLASS,uint32_t (*)(void *,uint8_t))(interface,0);
        unsigned pro=CALL(AHV_USB_INTERFACE_PROTOCOL,uint32_t (*)(void *,uint8_t))(interface,0);
        if(pipes!=(i?2u:3u) || cls!=(i?0xffu:6u) || sub!=(i?0xfeu:1u) || pro!=(i?2u:1u))
            return AHV_USB_UNSUPPORTED;
        for(unsigned j=0;j<pipes;++j) {
            void *pipe=CALL(AHV_USB_INTERFACE_PIPE,void *(*)(void *,uint32_t,uint8_t))(interface,j,0);
            if(!pipe || at>=AHV_USB_FUNCTION_PIPES)return AHV_USB_UNSUPPORTED;
            uint32_t direction=CALL(AHV_USB_PIPE_DIRECTION,uint32_t (*)(void *))(pipe);
            uint32_t type=CALL(AHV_USB_PIPE_TYPE,uint32_t (*)(void *))(pipe);
            uint32_t mps=CALL(AHV_USB_PIPE_MPS,uint32_t (*)(void *,uint8_t))(pipe,0);
            uint32_t interval=CALL(AHV_USB_PIPE_INTERVAL,uint32_t (*)(void *,uint8_t))(pipe,0);
            if(direction>1 || type>3 || mps>UINT16_MAX || interval>UINT8_MAX)
                return AHV_USB_UNSUPPORTED;
            plan[at++]=(AhvUsbPipePlan){(uint8_t)direction,(uint8_t)type,
                (uint8_t)interval,(uint16_t)mps};
        }
    }
    return at==AHV_USB_FUNCTION_PIPES?0:AHV_USB_UNSUPPORTED;
}
static int hook_plan(void *receiver,void *interfaces,uint8_t *ids)
{
    AhvUsbPipePlan plan[AHV_USB_FUNCTION_PIPES];
    int rc=receiver==object?inspect_interfaces(interfaces,plan):AHV_USB_ARGUMENT;
    if(!rc)rc=ahv_usb_controller_plan(&controller,plan,AHV_USB_FUNCTION_PIPES,ids,
        AHV_USB_FUNCTION_PIPES);
    if(!rc)plan_interfaces=interfaces;
    else (void)ahv_usb_controller_descriptors(&controller,0);
    if(print)print("AppleHV USB endpoint plan: rc=%d interfaces=%u planned=%u\n",
        rc,array_count(interfaces),controller.planned);
    return (int)ioreturn(rc);
}
static void hook_configuration(void *receiver,void *interfaces)
{
    if(receiver==object)(void)ahv_usb_controller_configuration(&controller,
        interfaces==plan_interfaces && controller.descriptors_ready);
}
static int hook_activate(void *receiver,uint32_t ep,uint32_t type,uint32_t mps,uint32_t interval)
{
    return (int)ioreturn(receiver==object && ep<=0xff && type<=0xff && mps<=UINT16_MAX &&
        interval<=UINT8_MAX?ahv_usb_controller_activate(&controller,(uint8_t)ep,(uint8_t)type,
        (uint16_t)mps,(uint8_t)interval):AHV_USB_ARGUMENT);
}
static int hook_deactivate(void *receiver,uint8_t ep)
{return (int)ioreturn(receiver==object?ahv_usb_controller_deactivate(&controller,ep):AHV_USB_ARGUMENT);}
static void hook_power(void *receiver,uint8_t code,uint32_t current)
{if(receiver==object) {report.power_code=code;report.power_current=current;}}
static int hook_halted(void *receiver,uint8_t ep)
{
    int rc=receiver==object?ahv_usb_controller_halted(&controller,ep):AHV_USB_ARGUMENT;
    return rc==0?0:1; /* Hardware error must not advertise a clear halt. */
}
static void hook_toggle(void *receiver,uint8_t ep)
{if(receiver==object)(void)ahv_usb_controller_toggle(&controller,ep);}
static void hook_test(void *receiver,uint8_t selector)
{
    (void)receiver;(void)selector;
    /* Ingress rejects before stock status ACK. This is a fault if reached. */
    report.error=AHV_USB_UNSUPPORTED;
    (void)ahv_usb_controller_connect(&controller,0);
}
static int put(void *dictionary,const char *key,void *value,int owned)
{
    int ok=value && CALL(AHV_USB_DICTIONARY_INSERT,int (*)(void *,const char *,void *))(
        dictionary,key,value);
    if(owned)release(value);
    return ok;
}
static void *string(const char *s)
{return CALL(AHV_USB_STRING_CREATE,void *(*)(const char *))(s);}
static void *number(uint32_t n,unsigned bits)
{return CALL(AHV_USB_NUMBER_CREATE,void *(*)(uint64_t,uint32_t))(n,bits);}
static int append_string(void *array,const char *text)
{
    void *s=string(text);
    int ok=s && CALL(AHV_USB_ARRAY_APPEND,int (*)(void *,void *))(array,s);
    release(s);return ok;
}
static void *build_description(const char *serial,uint8_t attributes,uint8_t max_power)
{
    void *root=CALL(AHV_USB_DICTIONARY_CREATE,void *(*)(uint32_t))(12);
    void *configuration=0,*interfaces=0,*configurations=0;
    if(!root)return 0;
    if(!put(root,"vendorID",number(0x05ac,16),1) ||
       !put(root,"productID",number(0x1290,16),1) ||
       !put(root,"deviceID",number(1,16),1) ||
       !put(root,"deviceClass",number(0,8),1) ||
       !put(root,"deviceSubClass",number(0,8),1) ||
       !put(root,"deviceProtocol",number(0,8),1) ||
#if defined(AHV_USB_PINE64_IDENTITY) && AHV_USB_PINE64_IDENTITY == 1
       !put(root,"manufacturerString",string("PINE64"),1) ||
       !put(root,"productString",string("PinePhone v1.2a"),1) ||
#else
       !put(root,"manufacturerString",string("AppleHV Research"),1) ||
       !put(root,"productString",string("PinePhone iOS"),1) ||
#endif
       !put(root,"serialNumber",string(serial),1))goto failed;
    configuration=CALL(AHV_USB_DICTIONARY_CREATE,void *(*)(uint32_t))(5);
    interfaces=CALL(AHV_USB_ARRAY_CREATE,void *(*)(uint32_t))(2);
    configurations=CALL(AHV_USB_ARRAY_CREATE,void *(*)(uint32_t))(1);
    if(!configuration || !interfaces || !configurations)goto failed;
    if(!append_string(interfaces,"PTP") || !append_string(interfaces,"AppleUSBMux"))goto failed;
    if(!put(configuration,"Description",string("PTP + Mux"),1) ||
       !put(configuration,"DefaultConfiguration",CALL(AHV_USB_BOOLEAN_GET,void *(*)(int))(1),0) ||
       !put(configuration,"Attributes",number(attributes,8),1) ||
       !put(configuration,"MaxPower",number(max_power,8),1))goto failed;
    int ok=put(configuration,"Interfaces",interfaces,1);interfaces=0;
    if(!ok)goto failed;
    ok=CALL(AHV_USB_ARRAY_APPEND,int (*)(void *,void *))(configurations,configuration);
    release(configuration);configuration=0;
    if(!ok)goto failed;
    ok=put(root,"ConfigurationDescriptors",configurations,1);configurations=0;
    if(!ok)goto failed;
    return root;
failed:
    release(configurations);release(interfaces);release(configuration);release(root);return 0;
}
static int wire_valid(unsigned bytes)
{
    if(bytes<9 || bytes>sizeof(descriptor) || descriptor[0]!=9 || descriptor[1]!=2 ||
       ((unsigned)descriptor[2]|((unsigned)descriptor[3]<<8))!=bytes ||
       descriptor[4]!=2 || descriptor[5]!=1)return 0;
    unsigned at=0,interfaces=0,endpoints=0;
    while(at<bytes) {
        unsigned n=descriptor[at];
        if(n<2 || n>bytes-at)return 0;
        if(descriptor[at+1]==4) {
            if(n!=9 || interfaces>=2 || endpoints!=(interfaces?3u:0u) ||
               descriptor[at+2]!=interfaces || descriptor[at+3]!=0 ||
               descriptor[at+4]!=(interfaces?2:3) || descriptor[at+5]!=(interfaces?0xff:6) ||
               descriptor[at+6]!=(interfaces?0xfe:1) || descriptor[at+7]!=(interfaces?2:1))return 0;
            ++interfaces;
        } else if(descriptor[at+1]==5) {
            if(n<7 || endpoints>=5 || !interfaces || (interfaces==1 && endpoints>=3) ||
               (interfaces==2 && endpoints<3) || descriptor[at+2]!=controller.endpoint_ids[endpoints] ||
               descriptor[at+3]!=(endpoints==2?3:2) || descriptor[at+4]!=64 || descriptor[at+5]!=0 ||
               descriptor[at+6]!=(endpoints==2?64:0))return 0;
            ++endpoints;
        } else if(at && descriptor[at+1]==2)return 0;
        at+=n;
    }
    return interfaces==2 && endpoints==5;
}
static int publication_rejected(int rc)
{
    report.error=rc;(void)ahv_usb_controller_descriptors(&controller,0);return rc;
}
static int poll_action(void *receiver,void *a,void *b,void *d,void *e)
{
    (void)a;(void)b;(void)d;(void)e;
    if(receiver!=object || !report.published)return AHV_USB_NOT_READY;
    report.pending_functions=WORD(object,0x108)!=0;
    if(report.pending_functions)return AHV_USB_NOT_READY;
    if(!controller.descriptors_ready) {
        void *configurations=(void *)(uintptr_t)WORD(object,0xfc);
        void *accessory=(void *)(uintptr_t)WORD(object,0x100);
        void *interfaces=(void *)(uintptr_t)WORD(object,0x10c);
        if(WORD(object,0x58)!=(uintptr_t)description || !WORD(object,0xe4) || !WORD(object,0x5c) ||
           array_count(configurations)!=1 || array_count(accessory) || array_count(interfaces)!=2 ||
           !controller.planned) {
            if(print)print("AppleHV USB publication rejected: description=%u strings=%u control=%u configs=%u accessory=%u interfaces=%u plan=%u\n",
                WORD(object,0x58)==(uintptr_t)description,WORD(object,0xe4)!=0,WORD(object,0x5c)!=0,
                array_count(configurations),array_count(accessory),array_count(interfaces),controller.planned);
            return publication_rejected(AHV_USB_UNSUPPORTED);
        }
        void *configuration=array_get(configurations,0);
        if(!configuration || CALL(AHV_USB_CONFIGURATION_INTERFACES,void *(*)(void *))(
            configuration)!=plan_interfaces)return publication_rejected(AHV_USB_UNSUPPORTED);
        void *ids=(void *)(uintptr_t)WORD(configuration,0x0c);
        if(!ids || CALL(AHV_USB_DATA_LENGTH,uint32_t (*)(void *))(ids)!=5)
            return publication_rejected(AHV_USB_UNSUPPORTED);
        const uint8_t *raw=CALL(AHV_USB_DATA_BYTES,const uint8_t *(*)(void *))(ids);
        if(!raw)return publication_rejected(AHV_USB_UNSUPPORTED);
        for(unsigned i=0;i<5;++i)if(raw[i]!=controller.endpoint_ids[i])
            return publication_rejected(AHV_USB_UNSUPPORTED);
        unsigned n=CALL(AHV_USB_CONFIGURATION_DESCRIPTOR,uint32_t (*)(void *,void *,uint32_t,
            uint8_t,uint8_t,uint8_t))(configuration,descriptor,sizeof(descriptor),1,0,0);
        if(!wire_valid(n))return publication_rejected(AHV_USB_UNSUPPORTED);
        report.descriptor_bytes=n;
        int rc=ahv_usb_controller_descriptors(&controller,1);
        if(print)print("AppleHV USB publication: pending=0 pipes=5 descriptor=%u FS-only=1 ready=%u connect=%u\n",
            n,controller.descriptors_ready,controller.connected);
        return rc;
    }
    return ahv_usb_controller_reconcile(&controller);
}
typedef struct {uint8_t endpoint;void *bytes;uint32_t count,*actual;int setup;unsigned event;} Frame;
static int next_action(void *receiver,void *frame,void *b,void *d,void *e)
{
    (void)b;(void)d;(void)e;Frame *f=frame;
    return receiver==object?ahv_usb_next_in(&controller.transfers,f->endpoint,f->bytes,f->count,
        f->actual):AHV_USB_ARGUMENT;
}
static int ack_action(void *receiver,void *frame,void *b,void *d,void *e)
{
    (void)b;(void)d;(void)e;Frame *f=frame;
    return receiver==object?ahv_usb_in_acked(&controller.transfers,f->endpoint):AHV_USB_ARGUMENT;
}
static int out_action(void *receiver,void *frame,void *b,void *d,void *e)
{
    (void)b;(void)d;(void)e;Frame *f=frame;
    return receiver==object?ahv_usb_receive_out(&controller.transfers,f->endpoint,f->bytes,
        f->count):AHV_USB_ARGUMENT;
}
static int control_action(void *receiver,void *frame,void *b,void *d,void *e)
{
    (void)b;(void)d;(void)e;Frame *f=frame;
    if(receiver!=object || !f->bytes || f->count>64)return AHV_USB_ARGUMENT;
    if(f->setup && !ahv_usb_controller_setup_allowed(f->bytes,f->count)) {
        int in=ahv_usb_controller_stall(&controller,0x80,1);
        int out=ahv_usb_controller_stall(&controller,0,1);
        return in?in:out?out:AHV_USB_UNSUPPORTED;
    }
    CALL(AHV_USB_FAMILY_CONTROL_RECEIVE,void (*)(void *,const void *,uint8_t,uint32_t))(
        object,f->bytes,(uint8_t)(f->setup!=0),f->count);
    return 0;
}
static int event_action(void *receiver,void *frame,void *b,void *d,void *e)
{
    (void)b;(void)d;(void)e;Frame *f=frame;
    if(receiver!=object || f->event>AHV_USB_EVENT_RESUME)return AHV_USB_ARGUMENT;
    unsigned slot=f->event==AHV_USB_EVENT_RESET?0x394:f->event==AHV_USB_EVENT_SUSPEND?0x390:0x398;
    if(f->event==AHV_USB_EVENT_RESET)controller.configuration=0;
    METHOD(object,slot,void (*)(void *))(object);return 0;
}
static int cancel_action(void *receiver,void *frame,void *b,void *d,void *e)
{
    (void)b;(void)d;(void)e;Frame *f=frame;
    return receiver==object?ahv_usb_controller_abort(&controller,f->endpoint,
        AHV_USB_CANCELLED):AHV_USB_ARGUMENT;
}
static int clear_control_action(void *receiver,void *a,void *b,void *d,void *e)
{
    (void)a;(void)b;(void)d;(void)e;
    if(receiver!=object)return AHV_USB_ARGUMENT;
    int rc=ahv_usb_controller_stall(&controller,0,0);
    return rc?rc:ahv_usb_controller_stall(&controller,0x80,0);
}
static int cable_action(void *receiver,void *frame,void *b,void *d,void *e)
{
    (void)b;(void)d;(void)e;Frame *f=frame;
    if(receiver!=object)return AHV_USB_ARGUMENT;
    CALL(f->setup?AHV_USB_FAMILY_CONNECT:AHV_USB_FAMILY_DISCONNECT,void (*)(void *))(object);
    return 0;
}
static int stop_action(void *receiver,void *a,void *b,void *d,void *e)
{
    (void)a;(void)b;(void)d;(void)e;
    if(receiver!=object)return AHV_USB_ARGUMENT;
    /* Deactivate stock clients before their abort completions, so Mux's real
     * aborted read callbacks do not resubmit. Then close native admission. */
    CALL(AHV_USB_FAMILY_DISCONNECT,void (*)(void *))(object);
    return ahv_usb_controller_stop(&controller,AHV_USB_CANCELLED);
}
static int action(int (*fn)(void *,void *,void *,void *,void *),void *frame)
{
    if(!object || !report.started || !thread_context() || !WORD(object,AHV_USB_GATE_OFFSET))
        return AHV_USB_NOT_READY;
    void *gate=(void *)(uintptr_t)WORD(object,AHV_USB_GATE_OFFSET);
    /* runAction may sleep on a disabled source. Reject it before entry;
     * all callbacks must stay on the actual retained family workloop. */
    if(!native_pointer(gate) || !BYTE(gate,0x14) ||
       CALL(AHV_USB_EVENT_LOOP,void *(*)(void *))(gate)!=loop)
        return AHV_USB_NOT_READY;
    return CALL(AHV_USB_GATE_RUN_ACTION,int (*)(void *,void *,void *,void *,void *,void *))(
        gate,(void *)(uintptr_t)fn,frame,0,0,0);
}
#if defined(AHV_USB_LOCKDOWN_CONNECT_GATE) && AHV_USB_LOCKDOWN_CONNECT_GATE == 1
static int lockdown_recycle_action(void *receiver,void *frame,void *b,void *d,void *e)
{
    (void)b;(void)d;(void)e;Frame *f=frame;
    if(receiver!=object || !f || report.callback_active || controller.stopped ||
       controller.transfers.stopping || !controller.descriptors_ready)return AHV_USB_NOT_READY;
    CALL(f->setup?AHV_USB_FAMILY_CONNECT:AHV_USB_FAMILY_DISCONNECT,void (*)(void *))(object);
    if(controller.error)return controller.error;
    if(f->setup)return 0;
    /* This is a genuine logical stock-client disconnect, not a fake absent
     * cable event. Close actual softconnect before abort completions. Native
     * endpoint_disable sets active=0 before finalizing each detached request. */
    int rc=ahv_usb_controller_connect(&controller,0);
    if(rc && rc!=AHV_USB_NOT_READY)return rc;
    if(controller.connected)return AHV_USB_IO;
    for(unsigned i=0;i<AHV_USB_FUNCTION_PIPES;++i) {
        uint8_t ep=controller.endpoint_ids[i];
        unsigned slot=(ep&15u)+((ep&0x80u)?AHV_USB_ENDPOINTS:0);
        if(controller.transfers.endpoints[slot].active) {
            rc=ahv_usb_controller_deactivate(&controller,ep);if(rc)return rc;
        }
    }
    for(unsigned i=0;i<AHV_USB_QUEUES;++i) {
        uint8_t ep=(uint8_t)((i%AHV_USB_ENDPOINTS)|(i>=AHV_USB_ENDPOINTS?0x80u:0));
        rc=ahv_usb_controller_abort(&controller,ep,AHV_USB_CANCELLED);if(rc)return rc;
        if((ep&15u) && controller.transfers.endpoints[i].active)return AHV_USB_BUSY;
    }
    if(ahv_usb_pending(&controller.transfers) || report.callback_active)return AHV_USB_BUSY;
    controller.configuration=0;return 0;
}
int ahv_usb_native_controller_lockdown_recycle(int on)
{
    if(on!=0 && on!=1)return AHV_USB_ARGUMENT;
    Frame f={.setup=on};return action(lockdown_recycle_action,&f);
}
#endif
typedef struct {int (*callback)(void *);void *context;} TransportAction;
static int transport_action(void *receiver,void *frame,void *b,void *d,void *e)
{
    (void)b;(void)d;(void)e;TransportAction *f=frame;
    return receiver==object && f && f->callback?f->callback(f->context):AHV_USB_ARGUMENT;
}
int ahv_usb_native_controller_serialized(int (*callback)(void *),void *context)
{
    if(!callback)return AHV_USB_ARGUMENT;
    TransportAction f={callback,context};return action(transport_action,&f);
}
typedef struct {void **owner,**workloop;} TimerContext;
static int timer_context_action(void *receiver,void *frame,void *b,void *d,void *e)
{
    (void)b;(void)d;(void)e;TimerContext *f=frame;
    if(receiver!=object || !f || !report.owned || !report.started ||
       !native_pointer(object) || !native_pointer(loop))return AHV_USB_NOT_READY;
    void *gate=(void *)(uintptr_t)WORD(object,AHV_USB_GATE_OFFSET);
    if(!native_pointer(gate) ||
       CALL(AHV_USB_EVENT_LOOP,void *(*)(void *))(gate)!=loop)
        return AHV_USB_NOT_READY;
    *f->owner=object;*f->workloop=loop;return 0;
}
int ahv_usb_native_controller_timer_context(void **owner,void **workloop)
{
    if(!owner || !workloop || owner==workloop)return AHV_USB_ARGUMENT;
    *owner=0;*workloop=0;
    TimerContext f={owner,workloop};return action(timer_context_action,&f);
}
int ahv_usb_native_controller_start(AhvUsbPrint logger,const AhvUsbTransport *transport,
                                    const char *serial,uint8_t attributes,uint8_t max_power)
{
    if(!logger || !serial || (attributes!=0x80 && attributes!=0xc0) || max_power>250)
        return AHV_USB_ARGUMENT;
    for(unsigned i=0;i<40;++i)if(!((serial[i]>='0' && serial[i]<='9') ||
        (serial[i]>='a' && serial[i]<='f') || (serial[i]>='A' && serial[i]<='F')))
        return AHV_USB_ARGUMENT;
    if(serial[40])return AHV_USB_ARGUMENT;
    if(object || loop)return AHV_USB_BUSY;
    report=(AhvUsbPublicationReport){.abi_version=1,.bytes=sizeof(report)};print=logger;
    if(!guards() || !thread_context())return AHV_USB_ARGUMENT;
    print("AppleHV USB publication: ABI guards accepted; loading stock family and Mux\n");
    AhvUsbMemory memory={0,memory_length,memory_prepare,memory_read,memory_write,memory_complete};
    int rc=ahv_usb_controller_init(&controller,&memory,transport);
    if(rc)return rc;
    if(!CALL(AHV_USB_LOAD_KEXT,int (*)(const char *))("com.apple.iokit.IOUSBDeviceFamily") ||
       !CALL(AHV_USB_LOAD_KEXT,int (*)(const char *))("com.apple.driver.AppleUSBDeviceMux"))
        return AHV_USB_NOT_READY;
    void *meta=(void *)(uintptr_t)AHV_USB_CONTROLLER_META;
    if(WORD(meta,0)!=AHV_USB_CONTROLLER_META_VTABLE)return AHV_USB_NOT_READY;
    parent=CALL(AHV_USB_PLATFORM,void *(*)(void))();
    if(!parent)return AHV_USB_NOT_READY;
    print("AppleHV USB publication: allocate loop/controller\n");
    loop=CALL(AHV_USB_CREATE_LOOP,void *(*)(void))();
    if(!loop)return AHV_USB_IO;
    object=CALL(AHV_USB_ALLOCATE_OBJECT,void *(*)(uint32_t))(AHV_USB_OBJECT_BYTES);
    if(!object) {release(loop);loop=0;return AHV_USB_IO;}
    CALL(AHV_USB_CONSTRUCTOR,void (*)(void *,void *))(object,meta);
    CALL(AHV_USB_INSTANCE_CONSTRUCTED,void (*)(void *))(meta);
    for(unsigned i=0;i<AHV_USB_VTABLE_BYTES/4;++i)
        table[i]=((const uint32_t *)(uintptr_t)AHV_USB_CONTROLLER_VTABLE)[i];
    table[4/4]=(uintptr_t)deleting;table[0x1dc/4]=(uintptr_t)get_loop;
    table[0x34c/4]=(uintptr_t)hook_connect;table[0x350/4]=(uintptr_t)hook_command;
    table[0x354/4]=(uintptr_t)hook_accessory;table[0x358/4]=(uintptr_t)hook_stall;
    table[0x35c/4]=(uintptr_t)hook_abort;table[0x360/4]=(uintptr_t)hook_submit;
    table[0x364/4]=(uintptr_t)hook_stage;table[0x368/4]=(uintptr_t)hook_apply;
    table[0x36c/4]=(uintptr_t)hook_speed;table[0x370/4]=(uintptr_t)hook_plan;
    table[0x374/4]=(uintptr_t)hook_configuration;table[0x378/4]=(uintptr_t)hook_activate;
    table[0x37c/4]=(uintptr_t)hook_deactivate;table[0x380/4]=(uintptr_t)hook_power;
    table[0x384/4]=(uintptr_t)hook_halted;table[0x388/4]=(uintptr_t)hook_toggle;
    table[0x38c/4]=(uintptr_t)hook_test;WORD(object,0)=(uintptr_t)table;report.owned=1;
    void *root=0;
    if(!CALL(AHV_USB_SERVICE_INIT,int (*)(void *,void *))(object,0))goto unpublished_failure;
    print("AppleHV USB publication: registry initialized; building bounded PTP+Mux description\n");
    root=build_description(serial,attributes,max_power);
    if(!root)goto unpublished_failure;
    if(!CALL(AHV_USB_REGISTRY_SET_PROPERTY,int (*)(void *,const char *,void *))(
        object,"IOUSBDeviceDeviceConfiguration",root))goto unpublished_failure;
    description=root;release(root);root=0;
    if(!CALL(AHV_USB_SERVICE_ATTACH,int (*)(void *,void *))(object,parent))goto unpublished_failure;
    /* Once base start is entered, retain even on a partial failure: its stock
     * source/notification cleanup ordering has not been runtime proven. */
    report.started=1;
    print("AppleHV USB publication: enter family_start object=0x%08x loop=0x%08x\n",
        (uint32_t)(uintptr_t)object,(uint32_t)(uintptr_t)loop);
    if(!CALL(AHV_USB_FAMILY_START,int (*)(void *,void *))(object,parent) ||
       !WORD(object,AHV_USB_GATE_OFFSET) || !WORD(object,0x54) ||
       CALL(AHV_USB_EVENT_LOOP,void *(*)(void *))(
           (void *)(uintptr_t)WORD(object,AHV_USB_GATE_OFFSET))!=loop) {
        report.error=AHV_USB_IO;return report.error;
    }
    print("AppleHV USB publication: family_start returned; gate=0x%08x installed=1 notifier=1; enter family_initialize\n",
        WORD(object,AHV_USB_GATE_OFFSET));
    CALL(AHV_USB_FAMILY_INITIALIZE,void (*)(void *))(object);
    report.published=1;
    print("AppleHV USB publication: controller=0x%08x loop=0x%08x gate=0x%08x owned=1 FS-only=1\n",
        (uint32_t)(uintptr_t)object,(uint32_t)(uintptr_t)loop,WORD(object,AHV_USB_GATE_OFFSET));
    return 0;
unpublished_failure:
    release(root);release(object);release(loop);loop=0;description=0;
    report.error=AHV_USB_IO;return report.error;
}
int ahv_usb_native_controller_poll(void)
{return action(poll_action,0);}
int ahv_usb_native_controller_next_in(uint8_t ep,void *bytes,uint32_t capacity,uint32_t *actual)
{Frame f={.endpoint=ep,.bytes=bytes,.count=capacity,.actual=actual};return action(next_action,&f);}
int ahv_usb_native_controller_ack_in(uint8_t ep)
{Frame f={.endpoint=ep};return action(ack_action,&f);}
int ahv_usb_native_controller_out(uint8_t ep,const void *bytes,uint32_t n)
{Frame f={.endpoint=ep,.bytes=(void *)(uintptr_t)bytes,.count=n};return action(out_action,&f);}
int ahv_usb_native_controller_control(const void *bytes,int setup,uint32_t n)
{Frame f={.bytes=(void *)(uintptr_t)bytes,.count=n,.setup=setup};return action(control_action,&f);}
int ahv_usb_native_controller_cancel(uint8_t ep)
{Frame f={.endpoint=ep};return action(cancel_action,&f);}
int ahv_usb_native_controller_clear_control_halt(void)
{return action(clear_control_action,0);}
int ahv_usb_native_controller_event(unsigned event)
{Frame f={.event=event};return action(event_action,&f);}
int ahv_usb_native_controller_cable(int present)
{
    if(present!=0 && present!=1)return AHV_USB_ARGUMENT;
    Frame f={.setup=present};return action(cable_action,&f);
}
int ahv_usb_native_controller_stop(void)
{return action(stop_action,0);}
const AhvUsbPublicationReport *ahv_usb_native_controller_report(void)
{
    report.planned=controller.planned;report.descriptors_ready=controller.descriptors_ready;
    report.connected=controller.connected;report.configured=controller.configuration;
    report.transport_error=controller.error;return &report;
}
