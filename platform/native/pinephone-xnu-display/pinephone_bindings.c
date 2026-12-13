/* SPDX-License-Identifier: MIT
 * Shared native panel bindings. The build injects a header selected by the
 * original kernel hash; no firmware addresses are inferred at runtime.
 */
#include "service.h"
#include "backlight.h"
#include "display.h"
#define W(p,o) (*(uint32_t *)((uint8_t *)(p)+(o)))
#define FN(a,t) ((t)(uintptr_t)(a))
#define V(p,o,t) FN(W((void *)(uintptr_t)W(p,0),o),t)
#define CONTEXT void *ctx __attribute__((unused))
static uintptr_t map(CONTEXT,uintptr_t pa,uint32_t size) {
    if (pa != 0x47c00000 || size != 0x3f5000) return 0;
    uintptr_t va=FN(AHV_DISPLAY_IO_MAP,uintptr_t (*)(uintptr_t,uint32_t))(pa,size);
    if (!va) return 0;
    /* Match the proven MMC2 Device descriptor path: no cached alias for DE. */
    uintptr_t end=FN(AHV_DISPLAY_MAP_DEVICE,uintptr_t (*)(uint32_t,uint32_t,uint32_t,int))
        (va,pa,pa+size,3);
    if (end != va+size) return 0;
    return va;
}
static uintptr_t map_io_page(uintptr_t pa) {
    uintptr_t va=FN(AHV_DISPLAY_IO_MAP,uintptr_t (*)(uintptr_t,uint32_t))(pa,0x1000);
    if (!va) return 0;
    uintptr_t end=FN(AHV_DISPLAY_MAP_DEVICE,uintptr_t (*)(uint32_t,uint32_t,uint32_t,int))
        (va,pa,pa+0x1000,3);
    return end==va+0x1000 ? va : 0;
}
static int set_backlight(CONTEXT,uint32_t level) {
    static AhvPinePhoneBacklightRegisters r;
    if (!r.r_pwm_control) {
        uintptr_t pwm=map_io_page(0x01f03000);
        uintptr_t rpio=map_io_page(0x01f02000);
        uintptr_t prcm=map_io_page(0x01f01000);
        uintptr_t pio=map_io_page(0x01c20000);
        if (!pwm || !rpio || !prcm || !pio) return -1;
        r.r_prcm_apb0_gate=(volatile uint32_t *)(prcm+0x428);
        r.r_prcm_apb0_reset=(volatile uint32_t *)(prcm+0x4b0);
        r.r_pwm_control=(volatile uint32_t *)(pwm+0x800);
        r.r_pwm_ch0_period=(volatile uint32_t *)(pwm+0x804);
        r.pl_cfg1=(volatile uint32_t *)(rpio+0xc04);
        r.ph_cfg1=(volatile uint32_t *)(pio+0x900);
        r.ph_data=(volatile uint32_t *)(pio+0x90c);
    }
    int status=ahv_pinephone_backlight_set(&r,level);
    FN(AHV_DISPLAY_LOG,int (*)(const char *,...))(
        "AppleHV display: backlight level=%u status=%d pwm=%08x/%08x pl=%08x ph=%08x/%08x\n",
        level,status,*r.r_pwm_control,*r.r_pwm_ch0_period,*r.pl_cfg1,
        *r.ph_cfg1,*r.ph_data);
    return status;
}
static void sync_scanout(CONTEXT,uintptr_t va,uint32_t size) {
    static uint32_t count;
    if (count++ < 10) {
        volatile uint32_t *pixels=(volatile uint32_t *)va;
        uint32_t nonzero=0, mixed=0;
        for (uint32_t i=0;i<size/4;i+=16) {
            uint32_t value=pixels[i];
            nonzero+=(value & 0x00ffffffu)!=0;
            mixed=(mixed<<5)^(mixed>>27)^value;
        }
        FN(AHV_DISPLAY_LOG,int (*)(const char *,...))(
            "AppleHV display: panel probe n=%u nonzero=%u mix=%08x\n",
            count,nonzero,mixed);
    }
    __asm__ volatile("dsb sy" ::: "memory");
#ifdef AHV_PANEL_THUMBNAIL_PROBE
    /* The 320x480 guest image is centered at (40, 240) and doubled onto
     * the 720x1440 panel. Read only one source-equivalent pixel per 4x4
     * guest block; keep the diagnostic out of the permanent build. */
    if (count <= 40u) {
        static const char hex[] = "0123456789abcdef";
        volatile const uint32_t *pixels = (volatile const uint32_t *)va;
        uint32_t luminance = 0, colored = 0;
        if (count == 4u) {
            FN(AHV_DISPLAY_LOG,int (*)(const char *,...))(
                "AppleHV thumbnail begin frame=%u width=80 height=120 rgb332\n",
                count);
        }
        for (uint32_t y = 0; y < 120u; ++y) {
            char row[161];
            for (uint32_t x = 0; x < 80u; ++x) {
                uint32_t pixel = pixels[(240u + 8u * y) * 720u +
                                        40u + 8u * x];
                uint32_t r = (pixel >> 16) & 255u;
                uint32_t g = (pixel >> 8) & 255u;
                uint32_t b = pixel & 255u;
                uint8_t rgb332 = (uint8_t)((r & 0xe0u) |
                                           ((g >> 3) & 0x1cu) |
                                           (b >> 6));
                luminance += r + g + b;
                colored += (r | g | b) != 0u;
                row[2u * x] = hex[rgb332 >> 4];
                row[2u * x + 1u] = hex[rgb332 & 15u];
            }
            row[160] = 0;
            if (count == 4u) {
                FN(AHV_DISPLAY_LOG,int (*)(const char *,...))(
                    "AHVTH%u:%s\n", y, row);
            }
        }
        FN(AHV_DISPLAY_LOG,int (*)(const char *,...))(
            "AppleHV thumbnail stats frame=%u luminance=%u colored=%u\n",
            count, luminance, colored);
        if (count == 4u) {
            FN(AHV_DISPLAY_LOG,int (*)(const char *,...))(
                "AppleHV thumbnail end frame=%u\n", count);
        }
    }
#endif
}
static void *timer_create(CONTEXT,void *owner,AhvDisplayTimerCallback action) {return FN(AHV_DISPLAY_TIMER_CREATE,void *(*)(void *,AhvDisplayTimerCallback))(owner,action);}
static void *work_loop(CONTEXT,void *owner) {return V(owner,AHV_DISPLAY_SLOT_WORK_LOOP,void *(*)(void *))(owner);}
static int add(CONTEXT,void *loop,void *event) {return V(loop,AHV_DISPLAY_SLOT_ADD_EVENT,int (*)(void *,void *))(loop,event);}
static int remove_event(CONTEXT,void *loop,void *event) {return V(loop,AHV_DISPLAY_SLOT_REMOVE_EVENT,int (*)(void *,void *))(loop,event);}
static void enable(CONTEXT,void *event) {V(event,AHV_DISPLAY_SLOT_ENABLE_EVENT,void (*)(void *))(event);}
static void cancel(CONTEXT,void *timer) {FN(AHV_DISPLAY_TIMER_CANCEL,void (*)(void *))(timer);}
static int arm(CONTEXT,void *timer,uint32_t us) {return FN(AHV_DISPLAY_TIMER_ARM,int (*)(void *,uint32_t))(timer,us);}
static void release(CONTEXT,void *object) {V(object,AHV_DISPLAY_SLOT_RELEASE,void (*)(void *))(object);}
static void *dictionary(CONTEXT,uint32_t capacity,uint32_t options) {return FN(AHV_DISPLAY_DICTIONARY_CREATE,void *(*)(uint32_t,uint32_t))(capacity,options);}
static int set(CONTEXT,void *dict,const char *key,const void *value) {return V(dict,AHV_DISPLAY_SLOT_DICTIONARY_SET,int (*)(void *,const char *,const void *))(dict,key,value);}
static void *surface(CONTEXT,void *root,void *dict) {return V(root,AHV_DISPLAY_SLOT_CREATE_SURFACE,void *(*)(void *,void *,void *))(root,0,dict);}
static void *physical(CONTEXT,uintptr_t pa,uint32_t size,uint32_t direction) {
    /* The loader prepares the default surface with the same private logo
     * image used at handoff. Preserve it until a real guest frame arrives. */
    return FN(AHV_DISPLAY_PHYSICAL_DESCRIPTOR,void *(*)(uint32_t,uint32_t,uint32_t))(pa,size,direction);
}
static void *descriptor(CONTEXT,void *s) {
#if AHV_DISPLAY_USES_IOSURFACE
    /* IOSurface accepts an optional device; NULL requests its CPU mapping. */
    return V(s,AHV_DISPLAY_SLOT_SURFACE_DESCRIPTOR,void *(*)(void *,void *))(s,0);
#else
    return V(s,AHV_DISPLAY_SLOT_SURFACE_DESCRIPTOR,void *(*)(void *))(s);
#endif
}
static uint32_t length(CONTEXT,void *d) {return FN(AHV_DISPLAY_DESCRIPTOR_LENGTH,uint32_t (*)(void *))(d);}
static void *active_mapping, *active_descriptor;
static uintptr_t active_address;
static void clear_mapping(void) {
    if (active_mapping) release(0,active_mapping);
    active_mapping=0; active_descriptor=0; active_address=0;
}
static uint32_t read_bytes(CONTEXT,void *d,uint32_t off,void *out,uint32_t size) {
    static uint32_t frame, raw_nonzero, rgb_nonzero;
    uint32_t bytes=length(0,d);
    if (off>bytes || size>bytes-off) return 0;
    if (d!=active_descriptor) {
        clear_mapping();
        active_mapping=FN(AHV_DISPLAY_DESCRIPTOR_MAP,void *(*)(void *,uint32_t))(d,0);
        if (!active_mapping) return 0;
        active_address=FN(AHV_DISPLAY_MAPPING_ADDRESS,uintptr_t (*)(void *))(active_mapping);
        if (!active_address || active_address+bytes<active_address) {
            clear_mapping(); return 0;
        }
        active_descriptor=d;
    }
    volatile const uint8_t *mapped=(volatile const uint8_t *)(active_address+off);
    /* The original surface mapping is expensive to read on the physical A53.
     * Transfer aligned XRGB pixels with one load instead of four byte loads;
     * retain byte access for any unaligned descriptor or caller buffer. */
    ahv_display_copy_mapped(mapped, out, size);
    uint32_t got=size;
    if (off==0) { frame++; raw_nonzero=0; rgb_nonzero=0; }
    if (frame<=8 && got==size && off+got<=0x96000) {
        const uint8_t *src=(const uint8_t *)out;
        for(uint32_t i=0;i<got;i++) {
            raw_nonzero += src[i]!=0;
            if ((i&3u)!=3u) rgb_nonzero += src[i]!=0;
        }
        if(off+got==0x96000)
            FN(AHV_DISPLAY_LOG,int (*)(const char *,...))(
                "AppleHV display: source frame=%u descriptor=%p rgb=%u raw=%u\n",
                frame,d,rgb_nonzero,raw_nonzero);
    }
    return got;
}
static void complete(CONTEXT,void *self) {FN(AHV_DISPLAY_COMPLETE_SWAP,void (*)(void *))(self);}
static void tick(CONTEXT,void *self,uint32_t ns) {FN(AHV_DISPLAY_FRAME_TICK,void (*)(void *,uint32_t))(self,ns);}
static void notify(CONTEXT,void *self,uint32_t a,uint32_t b,uint32_t c,uint32_t d,uint32_t e,uint32_t f)
{FN(AHV_DISPLAY_FRAME_NOTIFY,void (*)(void *,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t))(self,a,b,c,d,e,f);}
static void claim_graphics(CONTEXT) {FN(AHV_DISPLAY_CONSOLE,int (*)(void *,int))(0,7);}
static void restore_text(CONTEXT) {clear_mapping();FN(AHV_DISPLAY_CONSOLE,int (*)(void *,int))(0,6);}
/* Original HID display property ABI; no PMU transaction is issued here. */
static void *brightness_number;
static void *meta_cast(void *object,uintptr_t meta) {
    return FN(AHV_DISPLAY_META_CAST,void *(*)(void *,void *))(object,(void *)meta);
}
static void *dict_get(void *dictionary,const char *key) {
    return FN(AHV_DISPLAY_DICTIONARY_GET,void *(*)(void *,const char *))(dictionary,key);
}
static int dict_put(void *dictionary,const char *key,void *value) {
    return FN(AHV_DISPLAY_DICTIONARY_PUT,int (*)(void *,const char *,void *))(dictionary,key,value);
}
static void *number(uint32_t value) {
    return FN(AHV_DISPLAY_NUMBER_CREATE,void *(*)(uint64_t,uint32_t))(value,32u);
}
static int publish_backlight(CONTEXT,void *self,uint32_t level) {
    void *parameters=FN(AHV_DISPLAY_DICTIONARY_CREATE,void *(*)(uint32_t))(1);
    void *brightness=FN(AHV_DISPLAY_DICTIONARY_CREATE,void *(*)(uint32_t))(3);
    void *minimum=number(0),*maximum=number(1000),*value=number(level);
    int ok=parameters && brightness && minimum && maximum && value &&
        dict_put(brightness,"min",minimum) && dict_put(brightness,"max",maximum) &&
        dict_put(brightness,"value",value) && dict_put(parameters,"brightness",brightness) &&
        FN(AHV_DISPLAY_PROPERTY_OBJECT,int (*)(void *,const char *,void *))
            (self,"IODisplayParameters",parameters) &&
        FN(AHV_DISPLAY_PROPERTY_BOOLEAN,int (*)(void *,const char *,int))(self,"backlight-control",1);
    if (ok) {
        /* Keep one reference to the published number while the provider lives. */
        brightness_number=value;
        FN(AHV_DISPLAY_REGISTER_SERVICE,void (*)(void *,uint32_t))(self,0);
    } else {
        if(value) release(0,value);
    }
    if(brightness) release(0,brightness);
    if(parameters) release(0,parameters);
    if(minimum) release(0,minimum);
    if(maximum) release(0,maximum);
    return ok ? 0 : -1;
}
static int decode_brightness(CONTEXT,void *properties,uint32_t *level) {
    void *dictionary=meta_cast(properties,AHV_DISPLAY_DICTIONARY_META);
    if(!dictionary) return 1;
    void *value=dict_get(dictionary,"brightness");
    if(!value) return 1;
    if(!brightness_number) return -1;
    value=meta_cast(value,AHV_DISPLAY_NUMBER_META);
    if(!value) return -1;
    uint32_t n=FN(AHV_DISPLAY_NUMBER_U32,uint32_t (*)(void *))(value);
    if(n>1000) return -1;
    void *fade=dict_get(dictionary,"FadePeriod");
    void *ambient=dict_get(dictionary,"backlight-level");
    if((fade && !meta_cast(fade,AHV_DISPLAY_NUMBER_META)) ||
       (ambient && !meta_cast(ambient,AHV_DISPLAY_NUMBER_META))) return -1;
    *level=n;
    return 0;
}
static void store_brightness(CONTEXT,uint32_t level) {
    /* The original Apple ARM ABI places this method's uint64 in r1/r2;
     * spelling two words avoids the cross-compiler's eight-byte alignment. */
    FN(AHV_DISPLAY_NUMBER_SET,void (*)(void *,uint32_t,uint32_t))(brightness_number,level,0);
}
static void release_backlight(CONTEXT) {
    if(brightness_number) release(0,brightness_number);
    brightness_number=0;
}
static uint32_t legacy_set_properties(CONTEXT,void *self,void *properties) {
    return FN(AHV_DISPLAY_LEGACY_SET_PROPERTIES,uint32_t (*)(void *,void *))(self,properties);
}
const AhvDisplayServiceBindings ahv_display_service_bindings={
.layout=AHV_DISPLAY_LAYOUT,
 .context=0,.log=FN(AHV_DISPLAY_LOG,int (*)(const char *,...)),.panic=FN(AHV_DISPLAY_PANIC,void (*)(const char *)),
 .claim_graphics_console=claim_graphics,.restore_text_console=restore_text,
 .map_physical=map,.timer_create=timer_create,.get_work_loop=work_loop,
 .work_loop_add_event_source=add,.work_loop_remove_event_source=remove_event,
 .event_source_enable=enable,.timer_cancel=cancel,.timer_arm=arm,.release_object=release,
 .dictionary_create=dictionary,.dictionary_set=set,.create_global_surface=surface,
 .create_physical_descriptor=physical,.surface_descriptor=descriptor,.descriptor_length=length,
 .descriptor_read_bytes=read_bytes,.complete_swap=complete,.software_frame_tick=tick,.software_frame_notify=notify,
 .global_surface_true_slot=(const void *const *)AHV_DISPLAY_GLOBAL_TRUE_SLOT,
 .default_surface_physical_address=0x57f00000,.default_surface_length=0x96000,
 .scanout_physical_address=0x47c00000,.scanout_length=0x3f5000,.width=320,.height=480,.stride_bytes=1280,
 .panel_width=720,.panel_height=1440,.panel_stride_bytes=2880,.sync_scanout=sync_scanout,
 .set_backlight_level=set_backlight,
 /* Live PinePhone DT brightness minimum 0x306 / maximum 0x1000. */
 .minimum_visible_backlight_level=189u,
 .publish_backlight=publish_backlight,.decode_brightness=decode_brightness,
 .store_brightness=store_brightness,.legacy_set_properties=legacy_set_properties,
 .release_backlight=release_backlight,
 .physical_descriptor_direction=3,.timer_delay_microseconds=16667,.frame_elapsed_nanoseconds=16667000,
 .unsupported_register_status=0xe00002c7
};
