/* SPDX-License-Identifier: MIT */
/* Shared AppleM68Buttons wrapper and PinePhone polled backend.
 * The image builder supplies a checked exact-kernel ABI header.
 */
#include "physical_buttons.h"
#ifdef AHV_NATIVE_BATTERY
#include "battery_native.h"
#include "touch_bridge.h"
#ifdef AHV_USB_INPUT_SOURCE_MA
#include "usb_input.h"
#ifdef AHV_NATIVE_POWEROFF
#include "poweroff.h"
#endif
#if AHV_USB_INPUT_SOURCE_MA != 900
#error "the native USB input binding supports only the reviewed 900 mA budget"
#endif
#endif
#ifndef AHV_BATTERY_LOG_POLL
#define AHV_BATTERY_LOG_POLL 100u
#endif
#if AHV_BATTERY_LOG_POLL < 1
#error "battery log cadence must be positive"
#endif
#endif
#ifdef AHV_TOUCH_GATE0
/* Forward declaration for the QEMU-only unanswered-transfer gate. */
int ahv_touch_spi_wrapper_observe(void *nub, uintptr_t tx,
                                  uintptr_t tx_length, uintptr_t rx,
                                  uintptr_t caller, const uint32_t *stack);
#include "twi0_probe.h"
#include "gt917s_config.h"
#ifdef AHV_TOUCH_DELIVERY
#include "touch_bridge.h"
#endif
#endif
#ifdef AHV_TOUCH_RESPONDER
#include "z2_spi.h"
#if AHV_Z2_LOGICAL_SPI
extern int ahv_touch_spi_session_ready(void *nub);
#endif
#endif
#include <stddef.h>
#include <stdint.h>
#if defined(AHV_HARDWARE_TRIAL_CABLE_READ) && (!defined(AHV_HARDWARE_TRIAL_RUN) || !defined(AHV_NATIVE_BATTERY) || !defined(AHV_USB_INPUT_SOURCE_MA))
#error Trial cable measurement requires the guarded trial and native battery/USB input bindings
#endif
#ifndef AHV_NATIVE_INPUT_BINDINGS
#error "native input requires a checked generated input/power binding header"
#endif
#ifdef AHV_INPUT_TRIAL_ADMISSION
#include "trial_admission.h"
#ifdef AHV_SENSOR_SPAN_GUARD
#include "sensor_span_guard.h"
#endif
#if !defined(AHV_INPUT_TRIAL_BUILD) || !defined(AHV_INPUT_TRIAL_KERNEL_SHA256) || !defined(AHV_HARDWARE_TRIAL_RUN) || !defined(AHV_HARDWARE_TRIAL_POLL) || !defined(AHV_HARDWARE_TRIAL_CLEANUP) || !defined(AHV_HARDWARE_TRIAL_CLEAN_STATUS) || !defined(AHV_NATIVE_POWEROFF) || !defined(AHV_USB_INPUT_SOURCE_MA)
#error Trial admission requires exact identity and guarded RUN/POLL/CLEANUP/clean-status halt lifecycle
#endif
#if AHV_INPUT_ALLOCATE_CALL != 0xc002aad1u || AHV_INPUT_ENTER_DELAYED != 0xc002ae39u || AHV_INPUT_BUTTON_VTABLE != 0xc065ad80u || AHV_INPUT_TRIAL_SENSOR_ONLY != 1
#error Trial admission is sensor-only and exact 7E18; legacy/default inputs stay unchanged
#endif
#if (AHV_HARDWARE_TRIAL_CLEAN_STATUS & 3u) || !((AHV_HARDWARE_TRIAL_CLEAN_STATUS >= AHV_TRIAL_SENSOR_BASE && AHV_HARDWARE_TRIAL_CLEAN_STATUS < AHV_TRIAL_SENSOR_BASE+AHV_TRIAL_SENSOR_BYTES) || (AHV_HARDWARE_TRIAL_CLEAN_STATUS >= AHV_TRIAL_USB_BASE && AHV_HARDWARE_TRIAL_CLEAN_STATUS < AHV_TRIAL_USB_BASE+AHV_TRIAL_USB_BYTES))
#error Trial clean-status entry must be ARM-aligned inside an initially CRC-guarded payload
#endif
#endif
#ifdef AHV_CAMERA_GATE0
#include "camera_gate0.h"
#endif

typedef void *(*AllocateCall)(void (*)(void *, void *), void *);
typedef void (*IntervalDeadline)(uint32_t, uint32_t, uint64_t *);
typedef void (*EnterDelayed)(void *, uint32_t, uint32_t);
typedef uintptr_t (*MapIO)(uintptr_t, uint32_t);
typedef uintptr_t (*MapDevice)(uintptr_t, uintptr_t, uintptr_t, uint32_t);
typedef void (*Uptime)(uint32_t *);
typedef void (*KeyboardEvent)(void *, uint32_t, uint32_t,
                              uint32_t, uint32_t, uint32_t, uint32_t);
typedef void (*Print)(const char *, ...);

enum {
    R_PRCM = 0x01f01000,
    RSB_PAGE = 0x01f03000,
    LRADC_PAGE = 0x01c21000,
    RSB_RUNTIME_ADDRESS = 0x002d0000,
    PEK_IRQ_STATUS = 0x4c,
    LRADC_OFFSET = 0x800,
};

static const AllocateCall allocate_call = (AllocateCall)(uintptr_t)AHV_INPUT_ALLOCATE_CALL;
static const IntervalDeadline interval_deadline =
    (IntervalDeadline)(uintptr_t)AHV_INPUT_INTERVAL_DEADLINE;
static const EnterDelayed enter_delayed = (EnterDelayed)(uintptr_t)AHV_INPUT_ENTER_DELAYED;
static const MapIO map_io = (MapIO)(uintptr_t)AHV_INPUT_MAP_IO;
static const MapDevice map_device = (MapDevice)(uintptr_t)AHV_INPUT_MAP_DEVICE;
static const Uptime uptime = (Uptime)(uintptr_t)AHV_INPUT_UPTIME;
static const Print kprintf = (Print)(uintptr_t)AHV_INPUT_LOG;

#if defined(AHV_HARDWARE_TRIAL_RUN) || defined(AHV_RESTART_TRACE_ENTRY) || defined(AHV_FINAL_RESET_PREPARE)
/* Explicit temporary profile only. Both flat payloads include their BSS;
 * verify them before any call can mutate it. Normal profiles omit this. */
static uint32_t trial_crc(uint32_t base,uint32_t count)
{
    const volatile uint8_t *p=(const volatile uint8_t *)(uintptr_t)base;
    uint32_t v=~0u;
    while(count--) {v^=*p++;for(unsigned b=0;b<8;++b)v=(v>>1)^((0u-(v&1u))&0xedb88320u);}
    return ~v;
}
#endif
#ifdef AHV_HARDWARE_TRIAL_RUN
#ifdef AHV_HARDWARE_TRIAL_CABLE_READ
int ahv_trial_usb_cable_read(uint8_t *present);
#endif
static uint32_t hardware_trial_checked;
static void hardware_trial_run(void)
{
#ifdef AHV_SENSOR_SPAN_GUARD
    int span_error=ahv_sensor_span_guard(kprintf);
    if(span_error) {
        ahv_input_trial_operation_result(span_error);
        ((Print)(uintptr_t)AHV_INPUT_PANIC)("AppleHV sensor span guard error=%d",span_error);
        return;
    }
#endif
    if(trial_crc(AHV_TRIAL_SENSOR_BASE,AHV_TRIAL_SENSOR_BYTES)!=AHV_TRIAL_SENSOR_CRC32 ||
       trial_crc(AHV_TRIAL_USB_BASE,AHV_TRIAL_USB_BYTES)!=AHV_TRIAL_USB_CRC32) {
#ifdef AHV_INPUT_TRIAL_ADMISSION
        ahv_input_trial_operation_result(AHV_INPUT_TRIAL_GUARD);
#endif
        ((Print)(uintptr_t)AHV_INPUT_PANIC)("AppleHV hardware trial payload guard failed");
        return;
    }
    hardware_trial_checked=1;
#ifdef AHV_HARDWARE_TRIAL_CABLE_READ
    int rc=((int (*)(Print,MapIO,MapDevice,int (*)(uint8_t *)))(uintptr_t)AHV_HARDWARE_TRIAL_RUN)(
        kprintf,map_io,map_device,ahv_trial_usb_cable_read);
#else
    int rc=((int (*)(Print,MapIO,MapDevice))(uintptr_t)AHV_HARDWARE_TRIAL_RUN)(
        kprintf,map_io,map_device);
#endif
#ifdef AHV_INPUT_TRIAL_ADMISSION
    ahv_input_trial_operation_result(rc);
#endif
    if(rc) ((Print)(uintptr_t)AHV_INPUT_PANIC)("AppleHV hardware trial returned error=%d",rc);
}
#endif

static AhvPhysicalButtons state;
static void *button_service;
static void *poll_call;
static volatile uint32_t *rsb;
static volatile uint32_t *lradc;
#if defined(AHV_BATTERY_POWER_PROBE) || defined(AHV_NATIVE_BATTERY)
static volatile uint32_t *pio;
#endif
#ifdef AHV_NATIVE_BATTERY
static volatile uint32_t *ths;
static int rsb_byte(uint8_t command, uint8_t reg, uint8_t *value);
static int battery_read(void *context, uint8_t reg, uint8_t *value)
{
    (void)context;
    return rsb_byte(0x8b, reg, value);
}
#endif
static uint64_t deadline;
static uint32_t poll_count;
static uint32_t rsb_errors;
static uint32_t hid_errors;
static volatile uint32_t *device_page(uintptr_t physical);
#ifdef AHV_USB_INPUT_SOURCE_MA
static AhvUsbInput native_usb_input;
static uint32_t native_usb_attempted;
static volatile uint32_t native_power_stopping;
#endif
#ifdef AHV_CAMERA_GATE0
#ifndef AHV_CAMERA_PROBE_VA
#error "camera probe requires an independently reviewed module address"
#endif
typedef void (*CameraProbe)(volatile uint32_t *, Print, MapIO, MapDevice);
#endif
#ifdef AHV_WDOG_RECOVERY
/* The PPI30 trampoline reads this word directly; it never calls into the
 * button thread or touches the mapper from interrupt context. */
volatile uint32_t *ahv_recovery_wdog_irq_page;
volatile uint32_t ahv_recovery_wdog_irq_pets;
static uint32_t recovery_wdog_shutdown_noted;

static void recovery_wdog_arm(void)
{
    /* Map WDOG0 independently: QEMU and phone timer layouts differ. */
    volatile uint32_t *wdog = device_page(0x01c20c00u);
    if (!wdog) {
        kprintf("AppleHV watchdog recovery: WDOG0 Device map unavailable\n");
        return;
    }
    wdog[0xb4 / 4] = 1u;    /* Whole-system reset. */
    wdog[0xb8 / 4] = 0xb1u; /* Verified physical A64 interval: 16 seconds. */
    wdog[0xb0 / 4] = 0x14afu; /* Reload key 0xa57, bit 0. */
    __asm__ volatile("dsb sy" ::: "memory");
    ahv_recovery_wdog_irq_page = wdog;
    kprintf("AppleHV watchdog recovery: mode=%08x cfg=%08x\n",
            wdog[0xb8 / 4], wdog[0xb4 / 4]);
}

#endif

/* QEMU may set this symbol over GDB. The same poll and original HID dispatch
 * handle both injected and physical levels. Its default is always zero. */
volatile uint32_t ahv_test_keys;
volatile uint32_t ahv_start_enter_count;
volatile uint32_t ahv_start_original_returned;
volatile uint32_t ahv_ready_values[3];
volatile uint32_t ahv_start_args[2];
volatile uint32_t ahv_start_stage;

/* AppleM68Buttons' initial-state method otherwise queries GPIO event
 * sources installed by its Samsung start path. The native service begins
 * with all keys released and reports changes through HID dispatch. */
uint32_t ahv_native_button_state(void)
{
    return 0;
}

static volatile uint32_t *device_page(uintptr_t physical)
{
    uintptr_t mapped = map_io(physical, 0x1000);
    if (!mapped || map_device(mapped, physical, physical + 0x1000, 3) !=
                   mapped + 0x1000) {
        return NULL;
    }
    return (volatile uint32_t *)mapped;
}

static int rsb_byte(uint8_t command, uint8_t reg, uint8_t *value)
{
    if (!rsb || (rsb[0] & 0x80u)) {
        return 0;
    }
    rsb[3] = rsb[3] & 7u;  /* clear stale W1C transfer status */
    rsb[0x2c / 4] = command;
    rsb[0x30 / 4] = RSB_RUNTIME_ADDRESS;
    rsb[0x10 / 4] = reg;
    if (command == 0x4e) {
        rsb[0x1c / 4] = *value;
    }
    rsb[0] = 0x80;
    __asm__ volatile("dsb sy" ::: "memory");
    uint32_t tries = 100000;
    while ((rsb[0] & 0x80u) && --tries) {
    }
    if (!tries) {
        return 0;
    }
    uint32_t status = rsb[3] & 7u;
    rsb[3] = status;
    if (status != 1) {
        return 0;
    }
    if (command == 0x8b) {
        *value = (uint8_t)rsb[0x1c / 4];
    }
    return 1;
}

static void native_rsb_map(void)
{
#ifndef AHV_QEMU_ONLY
    if (rsb) return;
    volatile uint32_t *prcm = device_page(R_PRCM);
    if (prcm && (prcm[0x428 / 4] & 8u) && (prcm[0x4b0 / 4] & 8u)) {
        volatile uint32_t *page = device_page(RSB_PAGE);
        if (page) rsb = page + 0x400 / 4;
    }
#endif
}

#ifdef AHV_USB_INPUT_SOURCE_MA
static int native_usb_write(void *context, uint8_t reg, uint8_t value)
{
    (void)context;
    return rsb_byte(0x4e, reg, &value);
}

/* The reviewed guest uses CPU0 only. Each RSB operation has a bounded busy
 * wait. Keep the complete field transaction atomic against shutdown and the
 * button poll; restore the caller's IRQ mask before console output. */
static uint32_t native_power_lock(void)
{
    uint32_t psr;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid i" : "=r"(psr) :: "memory");
    return psr;
}

static void native_power_unlock(uint32_t psr)
{
    __asm__ volatile("dsb sy\n\tmsr cpsr_c, %0" :: "r"(psr) : "memory");
}

#ifdef AHV_HARDWARE_TRIAL_CABLE_READ
/* Explicit trial only. The owned PHY lease can call with IRQs already masked;
 * preserve that incoming state. No PMIC mode/address/regulator write occurs. */
int ahv_trial_usb_cable_read(uint8_t *present)
{
    if(!present)return -2;
    uint32_t psr=native_power_lock();uint8_t source=0;int rc=-4;
    if(!native_power_stopping && battery_read(NULL,0,&source)) {
        /* AXP803 POWER_INPUT_STATUS: VBUS present AND available. AC input
         * status alone is not evidence of a USB cable. */
        *present=(uint8_t)((source&0x30u)==0x30u);rc=0;
    }
    native_power_unlock(psr);return rc;
}
#endif

static void native_power_poll(void)
{
    if (native_power_stopping || poll_count < 250u || poll_count % 50u) return;
    uint32_t psr = native_power_lock();
    int first = !native_usb_attempted;
    int before = native_usb_input.active;
    int result;
    if (first) {
        native_usb_attempted = 1;
        const AhvUsbInputIO io = {NULL, battery_read, native_usb_write};
        result = ahv_usb_input_begin(&native_usb_input, &io, AHV_USB_INPUT_SOURCE_MA);
    } else {
        result = ahv_usb_input_check(&native_usb_input);
    }
    int active = native_usb_input.active;
    int pending = native_usb_input.restore_pending;
    native_power_unlock(psr);
    if (first || result || before != active)
        kprintf("AppleHV USB input: %s error=%d source_ma=%u active=%u pending=%u\n",
                first ? "begin" : "monitor", result, AHV_USB_INPUT_SOURCE_MA,
                active, pending);
}

void ahv_native_power_shutdown(void)
{
#ifdef AHV_INPUT_TRIAL_ADMISSION
    int admission_rc=ahv_input_trial_close();
    if(admission_rc) {
        ((Print)(uintptr_t)AHV_INPUT_PANIC)("AppleHV input trial not quiescent error=%d",admission_rc);
        return;
    }
#endif
#ifdef AHV_HARDWARE_TRIAL_CLEANUP
    if(hardware_trial_checked) {
        int rc=((int (*)(void))(uintptr_t)AHV_HARDWARE_TRIAL_CLEANUP)();
        if(rc) {
#ifdef AHV_INPUT_TRIAL_ADMISSION
            (void)ahv_input_trial_cleanup_record(rc,0);
#endif
            ((Print)(uintptr_t)AHV_INPUT_PANIC)("AppleHV hardware trial cleanup failed error=%d",rc);
            return;
        }
    }
#endif
#ifdef AHV_INPUT_TRIAL_ADMISSION
    /* Never-entered guarded trial owns no hardware. Otherwise the original
     * wrapper must verify its CLOSED cached report; cleanup rc alone is not
     * that proof. Call/module/state/mapping refs remain resident until reset. */
    int clean_status=hardware_trial_checked?
        ((int (*)(void))(uintptr_t)AHV_HARDWARE_TRIAL_CLEAN_STATUS)():0;
    admission_rc=ahv_input_trial_cleanup_record(0,clean_status);
    if(admission_rc) {
        ((Print)(uintptr_t)AHV_INPUT_PANIC)("AppleHV input trial cleanup unverified error=%d",admission_rc);
        return;
    }
#endif
#ifdef AHV_CAMERA_SHUTDOWN_VA
    /* Join the camera work loop while interrupts and its timer still work,
     * before taking the PMIC lock or entering BSD unmount. */
    int camera_rc = ((int (*)(void))(uintptr_t)AHV_CAMERA_SHUTDOWN_VA)();
    if (camera_rc) {
        ((void (*)(const char *, ...))(uintptr_t)AHV_INPUT_PANIC)(
            "AppleHV camera: shutdown restore failed error=%d", camera_rc);
        return;
    }
#endif
    uint32_t psr = native_power_lock();
    native_power_stopping = 1;
    int before = native_usb_input.active;
    int result = 0;
    uint32_t attempts = 0;
    do {
        result = ahv_usb_input_end(&native_usb_input);
        ++attempts;
    } while (result && attempts < 3u);
    int active = native_usb_input.active;
    int pending = native_usb_input.restore_pending;
    native_power_unlock(psr);
    kprintf("AppleHV USB input: end error=%d was_active=%u active=%u "
            "pending=%u attempts=%u\n", result, before, active, pending, attempts);
}

#ifdef AHV_NATIVE_POWEROFF
static int halt_drain(void *context)
{
    (void)context;
    int rc=((int (*)(void))(uintptr_t)AHV_NATIVE_STORAGE_DRAIN)();
    kprintf("AppleHV halt: storage drain error=%d\n",rc);
    return rc;
}
static int halt_read(void *context,uint8_t reg,uint8_t *value)
{
    (void)context;
    uint32_t psr=native_power_lock();
    int ok=rsb_byte(0x8b,reg,value);
    native_power_unlock(psr);
    return ok;
}
static int halt_write(void *context,uint8_t reg,uint8_t value)
{
    (void)context;
    kprintf("AppleHV halt: AXP803 request reg=%x value=%x\n",reg,value);
    uint32_t psr=native_power_lock();
    int ok=rsb_byte(0x4e,reg,&value);
    native_power_unlock(psr);
    return ok;
}
static int halt_backlight(void *context)
{
    (void)context;
    /* Existing display owns PH10 as output and PWM0. Verify that ownership,
     * then disable only its enable bits; no mapper/voltage/clock changes. */
    if (!pio || !rsb || ((pio[0x900/4]>>8)&15u)!=1) return -1;
    pio[0x90c/4]&=~(1u<<10);
    rsb[0x400/4]&=~0x50u; /* R_PWM control at mapped RSB page +0x800. */
    __asm__ volatile("dsb sy" ::: "memory");
    return (pio[0x90c/4]&(1u<<10)) || (rsb[0x400/4]&0x50u) ? -1 : 0;
}
_Noreturn void ahv_native_poweroff(void)
{
    uint32_t psr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(psr));
    kprintf("AppleHV halt: final path irq_mask=%u stopping=%u pending=%u\n",
            !!(psr&0x80),native_power_stopping,native_usb_input.restore_pending);
    int rc=AHV_POWEROFF_ARGUMENT;
    AhvPoweroffResult r={0};
    if (!(psr&0x80) && native_power_stopping && !native_usb_input.restore_pending
#ifdef AHV_INPUT_TRIAL_ADMISSION
        && ahv_input_trial_halt_ready()==0
#endif
       ) {
        const AhvPoweroffIO io={NULL,halt_drain,halt_read,halt_write,halt_backlight};
        rc=ahv_poweroff_request(&io,&r);
    }
    if (!rc) {
        /* Power can disappear before this instruction. If it does not, a
         * completed bus transfer alone is not successful device poweroff. */
        uint32_t lo,hi;
        __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(lo),"=r"(hi));
        uint64_t began=((uint64_t)hi<<32)|lo;
        for (uint32_t tries=0;tries<10000000u;++tries) {
            __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(lo),"=r"(hi));
            if ((((uint64_t)hi<<32)|lo)-began>=12000000u) break;
        }
    }
    ((void (*)(const char *,...))(uintptr_t)AHV_INPUT_PANIC)(
        "AppleHV halt failed error=%d drained=%u request=%u",rc,r.drained,r.requested);
    __asm__ volatile("cpsid aif\n\tdsb sy" ::: "memory");
    for (;;) __asm__ volatile("wfe");
}
#endif
#endif

#ifdef AHV_TOUCH_GATE0
/* Only the pinned AppleARMSPI call sites are patched. The exception-free
 * observers never call the original driver or touch its buffers. */
static volatile uint32_t touch_spi_transfers;
static volatile uint32_t touch_spi_mt_transfers;
static volatile uint32_t touch_spi_enqueues;
static volatile uint32_t touch_spi_last_caller;
static volatile uint32_t touch_spi_wrapper_caller;
static volatile uint32_t touch_spi_last_nub;
static volatile uint32_t touch_spi_core_args[6];
static volatile uint32_t touch_spi_wrapper_args[6];
static volatile uint32_t touch_spi_last_completion[3];
static volatile uint8_t *touch_spi_z2_driver;
static uint32_t touch_spi_z2_source_logged;
#ifdef AHV_TOUCH_DELIVERY
static AhvTwi0ProbeIO touch_twi_io;
static AhvTouchBridge touch_bridge;
static uint8_t touch_frame[AHV_MT44_MAX_BYTES];
static size_t touch_body_length;
static volatile uint32_t touch_frame_pending;
static uint32_t touch_frames_queued;
static uint32_t touch_frames_read;
static uint32_t touch_contacts_down;
static uint32_t touch_contacts_up;
static uint32_t touch_twi_errors;
/* GDB may change this word in a disposable QEMU guest: bit31=contact,
 * bits10..20=panel Y, bits0..9=panel X. Zero disables injection. */
volatile uint32_t ahv_test_touch;
static uint32_t touch_last_test_value;
#endif

void ahv_touch_driver_setup_observe(void *driver)
{
    /* Record the real driver; the poller checks source ownership and readiness. */
    touch_spi_z2_driver = (volatile uint8_t *)driver;
    touch_spi_z2_source_logged = 0;
}
#ifdef AHV_TOUCH_RESPONDER
static const AhvZ2SpiTransport touch_transport = {
    AHV_Z2_CALLER_DESCRIPTOR_CORE, AHV_Z2_TEXT_BEGIN, AHV_Z2_TEXT_END,
    AHV_Z2_RAW_MIN, AHV_Z2_RAW_MAX
};
static void *touch_spi_z2_nub;
static volatile uint32_t touch_spi_z2_ack_count;
static volatile uint32_t touch_spi_z2_short_ack_count;
static volatile uint32_t touch_spi_z2_raw_bootload_count;
static volatile uint32_t touch_spi_z2_data_count;
static volatile uint32_t touch_spi_z2_report_info_count;
static volatile uint32_t touch_spi_z2_unknown_report_info_count;
static volatile uint32_t touch_spi_z2_report_short_count;
static volatile uint32_t touch_spi_z2_short_write_count;
static volatile uint32_t touch_spi_z2_result_read_count;
static volatile uint32_t touch_spi_z2_register_write_count;
static volatile uint32_t touch_spi_z2_register_write_ack_count;
static volatile uint32_t touch_spi_z2_register_write_pending;
static volatile uint32_t touch_spi_z2_running;
static volatile uint32_t touch_spi_z2_calibration_count;
static volatile uint32_t touch_spi_z2_execute_count;
static volatile uint32_t touch_spi_z2_device_info_count;
static volatile uint32_t touch_spi_z2_raw_upper_caller;
static volatile uint32_t touch_spi_z2_next_count;
static volatile uint32_t touch_spi_z2_next_caller;
static volatile uint32_t touch_spi_z2_unknown_core_count;

void ahv_touch_controller_reset(void)
{
    touch_spi_z2_running = 0u;
    touch_spi_z2_register_write_pending = 0u;
#ifdef AHV_TOUCH_DELIVERY
    touch_frame_pending = 0u;
    touch_bridge.active_mask = 0u;
    touch_bridge.needs_full_end = 0u;
#endif
}
#endif

int ahv_touch_spi_transfer_observe(void *nub, uintptr_t tx,
                                   uintptr_t rx, uintptr_t length,
                                   uintptr_t caller, const uint32_t *stack)
{
#if AHV_Z2_LOGICAL_SPI
    if (!ahv_touch_spi_session_ready(nub)) return 2;
#endif
    ++touch_spi_transfers;
    touch_spi_last_caller = (uint32_t)caller;
    touch_spi_last_nub = (uint32_t)(uintptr_t)nub;
    touch_spi_core_args[0] = (uint32_t)tx;
    touch_spi_core_args[1] = (uint32_t)rx;
    touch_spi_core_args[2] = (uint32_t)length;
    /* At the core entry, the completion pointer is argument six. Store
     * addresses and lengths only; firmware contents are never sampled. */
    touch_spi_core_args[3] = stack[0];
    touch_spi_core_args[4] = stack[1];
    touch_spi_core_args[5] = stack[5];
    /* The pinned Z2 driver is prelinked in this text range. Log total calls
     * as well so a changed caller range cannot hide an active SPI path. */
    if ((caller & ~1u) >= AHV_Z2_TEXT_BEGIN &&
        (caller & ~1u) < AHV_Z2_TEXT_END) {
        ++touch_spi_mt_transfers;
    }
#ifdef AHV_TOUCH_RESPONDER
    if (touch_spi_z2_nub == nub && touch_spi_z2_ack_count >= AHV_Z2_MINIMUM_ACKS &&
        AHV_Z2_IS_DESCRIPTOR_CORE(caller) &&
        length >= AHV_Z2_RAW_MIN && length <= AHV_Z2_RAW_MAX) {
        /* c015b910 pushes five words and reserves six before invoking the
         * core, so its saved upper LR is at the core's entry SP+40. */
        uintptr_t upper_caller = stack[AHV_Z2_UPPER_STACK_WORD];
        touch_spi_z2_raw_upper_caller = (uint32_t)upper_caller;
        if ((!AHV_Z2_EXACT_PAYLOAD_CALLERS ||
             (AHV_Z2_IS_RAW_DESCRIPTOR(upper_caller) &&
              !stack[1] && !stack[2] && !stack[3] && !stack[4])) &&
            ahv_z2_spi_raw_bootload(&touch_transport, caller, upper_caller, tx, rx,
                                     length, stack[0], stack[5])) {
            /* A new accepted HBPP download begins a new controller session.
             * Power management may initiate this after an earlier EXEC; the
             * previous running ACK must not survive into the bootloader. */
            ahv_touch_controller_reset();
            ++touch_spi_z2_raw_bootload_count;
            if (touch_spi_z2_raw_bootload_count <= 5u) {
                kprintf("AppleHV Z2 SPI: raw bootload transfer accepted "
                        "len=%u upper=%08x completion=0 count=%u phase=HBPP\n",
                        (uint32_t)length, (uint32_t)upper_caller,
                        touch_spi_z2_raw_bootload_count);
            }
            return 1;
        }
    }
    if (touch_spi_z2_nub == nub && nub && length == 272u && !rx &&
        AHV_Z2_IS_DESCRIPTOR_CORE(caller)) {
        uintptr_t upper_caller = stack[AHV_Z2_UPPER_STACK_WORD];
        if ((!AHV_Z2_EXACT_PAYLOAD_CALLERS || AHV_Z2_IS_DATA_DESCRIPTOR(upper_caller)) &&
            !stack[0] && !stack[5] &&
            ahv_z2_spi_data_packet(&touch_transport, caller, upper_caller, tx, rx, length)) {
            ++touch_spi_z2_data_count;
            if (touch_spi_z2_data_count <= 5u) {
                kprintf("AppleHV Z2 SPI: DATA transfer accepted "
                        "len=%u upper=%08x count=%u\n",
                        (uint32_t)length, (uint32_t)upper_caller,
                        touch_spi_z2_data_count);
            }
            return 1;
        }
    }
    if (touch_spi_z2_nub == nub && nub) {
        /* Unknown transfers on this one nub must not enter the original
         * Samsung controller's unbounded completion wait. Length alone
         * does not distinguish a command from firmware, so never sample
         * the transmit buffer here. */
        ++touch_spi_z2_unknown_core_count;
        if (touch_spi_z2_unknown_core_count <= 8u) {
            kprintf("AppleHV Z2 SPI: unsupported core "
                    "tx_len=%u rx=%u caller=%08x\n",
                    (uint32_t)length, !!rx, (uint32_t)caller);
        }
        uint32_t lo, hi;
        __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(lo), "=r"(hi));
        uint64_t start = ((uint64_t)hi << 32) | lo;
        do {
            __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(lo), "=r"(hi));
        } while ((((uint64_t)hi << 32) | lo) - start < 2400000u);
        return 2;
    }
#endif
    return 0;
}

int ahv_touch_spi_wrapper_observe(void *nub, uintptr_t tx,
                                  uintptr_t tx_length, uintptr_t rx,
                                  uintptr_t caller, const uint32_t *stack)
{
#if AHV_Z2_LOGICAL_SPI
    if (!ahv_touch_spi_session_ready(nub)) return 2;
#endif
    touch_spi_wrapper_caller = (uint32_t)caller;
    touch_spi_last_nub = (uint32_t)(uintptr_t)nub;
    touch_spi_wrapper_args[0] = (uint32_t)tx;
    touch_spi_wrapper_args[1] = (uint32_t)tx_length;
    touch_spi_wrapper_args[2] = (uint32_t)rx;
    touch_spi_wrapper_args[3] = stack[0];
    touch_spi_wrapper_args[4] = stack[1];
    touch_spi_wrapper_args[5] = stack[2];
#ifdef AHV_TOUCH_RESPONDER
    /* Newer Z2 also has a PIO firmware path. Classify its guarded caller
     * before inspecting any control byte; these opaque bytes are discarded. */
    if (touch_spi_z2_nub == nub && nub && tx && !rx && !stack[0] && !stack[1]) {
        if (AHV_Z2_IS_RAW_PIO(caller) &&
            touch_spi_z2_ack_count >= AHV_Z2_MINIMUM_ACKS &&
            tx_length >= AHV_Z2_RAW_MIN && tx_length <= AHV_Z2_RAW_MAX &&
            !(tx_length & 3u)) {
            ahv_touch_controller_reset();
            ++touch_spi_z2_raw_bootload_count;
            return 1;
        }
        if (AHV_Z2_IS_DATA_PIO(caller) && tx_length == 272u) {
            ++touch_spi_z2_data_count;
            return 1;
        }
    }
    /* The measured first Z2 transaction has a NULL completion pointer:
     * it is a synchronous ACK poll, not an asynchronous bootload callback. */
    if (AHV_Z2_IS_ACK(caller) && stack[1] == 0u &&
        ahv_z2_spi_first_ack((const uint8_t *)tx, tx_length,
                             (uint8_t *)rx, stack[0], touch_spi_z2_running)) {
        touch_spi_z2_nub = nub;
        ++touch_spi_z2_ack_count;
        if (touch_spi_z2_ack_count <= 4u) {
            kprintf("AppleHV Z2 SPI: ACK poll answered caller=%08x "
                    "count=%u running=%u\n", (uint32_t)caller,
                    touch_spi_z2_ack_count, touch_spi_z2_running);
        }
        return 1;
    }
    if (touch_spi_z2_nub == nub && nub &&
        AHV_Z2_IS_SHORT_ACK(caller) &&
        touch_spi_z2_register_write_pending && stack[1] == 0u &&
        ahv_z2_spi_register_write_ack((const uint8_t *)tx, tx_length,
                                       (uint8_t *)rx, stack[0])) {
        touch_spi_z2_register_write_pending = 0u;
        ++touch_spi_z2_register_write_ack_count;
        if (touch_spi_z2_register_write_ack_count <= 8u) {
            kprintf("AppleHV Z2 SPI: register-write ACK answered "
                    "caller=%08x count=%u\n", (uint32_t)caller,
                    touch_spi_z2_register_write_ack_count);
        }
        return 1;
    }
    if (touch_spi_z2_nub == nub && nub &&
        AHV_Z2_IS_SHORT_ACK(caller) && stack[1] == 0u &&
        ahv_z2_spi_short_ack((const uint8_t *)tx, tx_length,
                              (uint8_t *)rx, stack[0], touch_spi_z2_running)) {
        ++touch_spi_z2_short_ack_count;
        if (touch_spi_z2_short_ack_count <= 5u) {
            kprintf("AppleHV Z2 SPI: ATN_ACK answered cmd=0000001a "
                    "tx_len=2 rx_len=2 caller=%08x count=%u running=%u\n",
                    (uint32_t)caller, touch_spi_z2_short_ack_count,
                    touch_spi_z2_running);
        }
        return 1;
    }
    if (touch_spi_z2_nub == nub && nub &&
        AHV_Z2_IS_REGISTER_WRITE(caller) && stack[1] == 0u &&
        ahv_z2_spi_register_write((const uint8_t *)tx, tx_length,
                                   (uint8_t *)rx, stack[0])) {
        touch_spi_z2_register_write_pending = 1u;
        /* This HBPP session begins returning the running ACK at the first
         * verified register write. A later raw download can reset it. */
        touch_spi_z2_running = ahv_z2_spi_next_running(
            touch_spi_z2_running, AHV_Z2_REGISTER_WRITE);
        ++touch_spi_z2_register_write_count;
        if (touch_spi_z2_register_write_count <= 8u) {
            kprintf("AppleHV Z2 SPI: register write accepted "
                    "caller=%08x count=%u\n", (uint32_t)caller,
                    touch_spi_z2_register_write_count);
        }
        return 1;
    }
    if (touch_spi_z2_nub == nub && nub &&
        AHV_Z2_IS_CALIBRATE(caller) && stack[1] == 0u &&
        ahv_z2_spi_calibration_request((const uint8_t *)tx, tx_length,
                                        (uint8_t *)rx, stack[0])) {
        ++touch_spi_z2_calibration_count;
        if (touch_spi_z2_calibration_count <= 4u) {
            kprintf("AppleHV Z2 SPI: calibration request accepted "
                    "caller=%08x count=%u\n", (uint32_t)caller,
                    touch_spi_z2_calibration_count);
        }
        return 1;
    }
    if (touch_spi_z2_nub == nub && nub &&
        AHV_Z2_IS_EXECUTE(caller) && stack[1] == 0u &&
        ahv_z2_spi_execute_request((const uint8_t *)tx, tx_length,
                                    (uint8_t *)rx, stack[0])) {
        touch_spi_z2_running = ahv_z2_spi_next_running(
            touch_spi_z2_running, AHV_Z2_EXECUTE);
        ++touch_spi_z2_execute_count;
        if (touch_spi_z2_execute_count <= 4u) {
            kprintf("AppleHV Z2 SPI: HBPP EXEC accepted "
                    "caller=%08x count=%u\n", (uint32_t)caller,
                    touch_spi_z2_execute_count);
        }
        return 1;
    }
    if (touch_spi_z2_nub == nub && nub &&
        AHV_Z2_IS_DEVICE_INFO(caller) && stack[1] == 0u &&
        ahv_z2_spi_device_info((const uint8_t *)tx, tx_length,
                                (uint8_t *)rx, stack[0])) {
        ++touch_spi_z2_device_info_count;
        if (touch_spi_z2_device_info_count <= 8u) {
            kprintf("AppleHV Z2 SPI: device info answered "
                    "caller=%08x count=%u\n", (uint32_t)caller,
                    touch_spi_z2_device_info_count);
        }
        return 1;
    }
    if (touch_spi_z2_nub == nub && nub &&
        AHV_Z2_IS_REPORT_INFO(caller) && stack[1] == 0u) {
        uint8_t report_id;
        if (ahv_z2_spi_report_info((const uint8_t *)tx, tx_length,
                                   (uint8_t *)rx, stack[0], &report_id)) {
            ++touch_spi_z2_report_info_count;
            if (touch_spi_z2_report_info_count <= 8u) {
                kprintf("AppleHV Z2 SPI: report-info answered "
                        "id=%02x count=%u\n", report_id,
                        touch_spi_z2_report_info_count);
            }
            return 1;
        }
        if (tx_length == 16u && tx && ((const uint8_t *)tx)[0] == 0xe3u &&
            ++touch_spi_z2_unknown_report_info_count <= 4u) {
            const uint8_t *request = (const uint8_t *)tx;
            uint16_t sum = 0;
            for (uint32_t i = 0; i < 14u; ++i) sum += request[i];
            kprintf("AppleHV Z2 SPI: unhandled report-info id=%02x "
                    "stage=%02x length=%u checksum=%04x expected=%04x\n",
                    request[1], request[2], (uint32_t)tx_length,
                    (uint32_t)request[14] | ((uint32_t)request[15] << 8),
                    (uint32_t)sum);
        }
    }
    if (touch_spi_z2_nub == nub && nub &&
        AHV_Z2_IS_REPORT_SHORT(caller) && stack[1] == 0u) {
        uint8_t stage, report_id;
        if (ahv_z2_spi_report_short((const uint8_t *)tx, tx_length,
                                     (uint8_t *)rx, stack[0],
                                     &report_id, &stage, AHV_Z2_FAMILY_ID)) {
            ++touch_spi_z2_report_short_count;
            if (touch_spi_z2_report_short_count <= 8u) {
                kprintf("AppleHV Z2 SPI: short report answered "
                        "id=%02x stage=%u count=%u\n", report_id, stage,
                        touch_spi_z2_report_short_count);
            }
            return 1;
        }
    }
    if (touch_spi_z2_nub == nub && nub &&
        AHV_Z2_IS_COMMAND_STATUS(caller) && stack[1] == 0u &&
        ahv_z2_spi_command_status((const uint8_t *)tx, tx_length,
                                   (uint8_t *)rx, stack[0])) {
        kprintf("AppleHV Z2 SPI: command status answered\n");
        return 1;
    }
    if (touch_spi_z2_nub == nub && nub &&
        AHV_Z2_IS_MEMREAD(caller) && stack[1] == 0u &&
        ahv_z2_spi_memread((const uint8_t *)tx, tx_length,
                            (uint8_t *)rx, stack[0])) {
        kprintf("AppleHV Z2 SPI: MemRead answered\n");
        return 1;
    }
    if (touch_spi_z2_nub == nub && nub &&
        AHV_Z2_IS_LONG_ACK(caller) && stack[1] == 0u &&
        ahv_z2_spi_long_ack((const uint8_t *)tx, tx_length,
                             (uint8_t *)rx, stack[0])) {
        kprintf("AppleHV Z2 SPI: long MemRead ACK answered\n");
        return 1;
    }
    if (touch_spi_z2_nub == nub && nub &&
        AHV_Z2_IS_SHORT_WRITE(caller) && stack[1] == 0u) {
        uint8_t report_id;
        if (ahv_z2_spi_short_control_write((const uint8_t *)tx,
                                            tx_length, (uint8_t *)rx,
                                            stack[0], &report_id)) {
            ++touch_spi_z2_short_write_count;
            if (touch_spi_z2_short_write_count <= 8u)
                kprintf("AppleHV Z2 SPI: short control write id=%02x "
                        "count=%u\n", report_id,
                        touch_spi_z2_short_write_count);
            return 1;
        }
    }
    if (touch_spi_z2_nub == nub && nub &&
        AHV_Z2_IS_SMALL_RESULT(caller) && stack[1] == 0u &&
        ahv_z2_spi_small_result_read((const uint8_t *)tx, tx_length,
                                       (uint8_t *)rx, stack[0])) {
        ++touch_spi_z2_result_read_count;
        if (touch_spi_z2_result_read_count <= 8u)
            kprintf("AppleHV Z2 SPI: small result read count=%u\n",
                    touch_spi_z2_result_read_count);
        return 1;
    }
#ifdef AHV_TOUCH_DELIVERY
    if (touch_spi_z2_nub == nub && nub && tx && rx &&
        (AHV_Z2_IS_FRAME_LENGTH(caller) || AHV_Z2_IS_FRAME_DATA(caller)) &&
        touch_frame_pending &&
        (((const uint8_t *)tx)[0] == 0xeau ||
         ((const uint8_t *)tx)[0] == 0xebu) &&
        stack[1] == 0u) {
        if (AHV_Z2_IS_FRAME_LENGTH(caller) &&
            ahv_z2_spi_frame_length((const uint8_t *)tx, tx_length,
                                     (uint8_t *)rx, stack[0],
                                     touch_body_length)) {
            static uint32_t length_count;
            if (++length_count <= 5u)
                kprintf("AppleHV Z2 frame: length mode=%02x body=%u "
                        "count=%u\n", ((const uint8_t *)tx)[0],
                        (uint32_t)touch_body_length, length_count);
            return 1;
        }
        if (AHV_Z2_IS_FRAME_DATA(caller) &&
            ahv_z2_spi_frame_data((const uint8_t *)tx, tx_length,
                                   (uint8_t *)rx, stack[0],
                                   touch_frame, touch_body_length)) {
            touch_frame_pending = 0u;
            ++touch_frames_read;
            if (touch_frames_read <= 5u)
                kprintf("AppleHV Z2 frame: read mode=%02x body=%u "
                        "count=%u\n", ((const uint8_t *)tx)[0],
                        (uint32_t)touch_body_length, touch_frames_read);
            return 1;
        }
    }
#endif
    if (touch_spi_z2_nub == nub && nub &&
        (caller & ~1u) >= AHV_Z2_TEXT_BEGIN &&
        (caller & ~1u) < AHV_Z2_TEXT_END) {
        ++touch_spi_z2_next_count;
        touch_spi_z2_next_caller = (uint32_t)caller;
        if (touch_spi_z2_next_count <= 8u) {
            kprintf("AppleHV Z2 SPI: unsupported wrapper "
                    "caller=%08x tx_len=%u rx_len=%u completion=%u\n",
                    touch_spi_z2_next_caller,
                    (uint32_t)tx_length, stack[0], !!stack[1]);
        }
        uint32_t lo, hi;
        __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(lo), "=r"(hi));
        uint64_t start = ((uint64_t)hi << 32) | lo;
        do {
            __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(lo), "=r"(hi));
        } while ((((uint64_t)hi << 32) | lo) - start < 2400000u);
        return 2;
    }
#endif
    return 0;
}

void ahv_touch_spi_enqueue_observe(void *controller, void *command)
{
    (void)controller;
    ++touch_spi_enqueues;
    if (command) {
        const uint32_t *words = (const uint32_t *)command;
        touch_spi_last_completion[0] = words[0x44 / 4];
        touch_spi_last_completion[1] = words[0x48 / 4];
        touch_spi_last_completion[2] = words[0x4c / 4];
    }
}

static uint32_t touch_twi_read(void *context, uint32_t offset)
{
    volatile uint32_t *page = (volatile uint32_t *)context;
    return page[offset / 4];
}

static void touch_twi_write(void *context, uint32_t offset, uint32_t value)
{
    volatile uint32_t *page = (volatile uint32_t *)context;
    page[offset / 4] = value;
    __asm__ volatile("dsb sy" ::: "memory");
}

static uint64_t touch_counter(void *context)
{
    uint32_t low, high;
    (void)context;
    __asm__ volatile("mrrc p15, 0, %0, %1, c14" :
                     "=r"(low), "=r"(high));
    return ((uint64_t)high << 32) | low;
}

static uint32_t touch_probe_attempted;
static uint32_t touch_backend_available;

static void touch_gate0_probe(void)
{
    if (touch_probe_attempted) return;
    touch_probe_attempted = 1u;
#ifdef AHV_QEMU_ONLY
    touch_backend_available = 1u;
    kprintf("AppleHV touch: QEMU contact injection backend\n");
    return;
#endif
    native_rsb_map();
    uint8_t gpio0 = 0, gpio0_voltage = 0;
    int rail = rsb && rsb_byte(0x8b, 0x90, &gpio0) &&
               rsb_byte(0x8b, 0x91, &gpio0_voltage);
    volatile uint32_t *ccu = device_page(0x01c20000u);
    uint32_t pll_cpux = ccu ? ccu[0] : 0;
    kprintf("AppleHV touch gate0: axp90=%02x axp91=%02x rail_read=%u "
            "pll_cpux=%08x\n", gpio0, gpio0_voltage, rail, pll_cpux);
    if (!rail || (gpio0 & 7u) != 3u) {
        kprintf("AppleHV touch gate0: stopped; LDO_IO0 is not confirmed on\n");
        return;
    }
    if (!ccu) {
        kprintf("AppleHV touch gate0: stopped; CCU mapping failed\n");
        return;
    }
    volatile uint32_t *twi = device_page(0x01c2ac00u);
    if (!twi) {
        kprintf("AppleHV touch gate0: stopped; TWI0 mapping failed\n");
        return;
    }
    /* Touch alone owns TWI0 on this build. PH0/PH1 function 2, TWI0 clock
     * and reset bits are read/modify/write; all other PIO and CCU bits stay. */
    ccu[0x6c / 4] |= 1u;
    ccu[0x2d8 / 4] |= 1u;
    uint32_t ph_cfg0 = ccu[0x8fc / 4];
    ccu[0x8fc / 4] = (ph_cfg0 & ~0xffu) | 0x22u;
    __asm__ volatile("dsb sy" ::: "memory");

    AhvTwi0ProbeIO io = {
        .context = (void *)twi,
        .read = touch_twi_read,
        .write = touch_twi_write,
        .counter = touch_counter,
        .stage_timeout_ticks = 120000u, /* 5 ms at the 24 MHz counter */
    };
    AhvTwi0ProbeResult result;
    uint8_t id[4] = {0};
    int status = ahv_twi0_probe_read(&io, 0x5d, 0x8140, id, 4, &result);
    kprintf("AppleHV touch gate0: id_status=%d id=%02x%02x%02x%02x "
            "stage=%u twi_status=%02x ctl=%02x lcr=%02x recovery=%u\n",
            status, id[0], id[1], id[2], id[3], result.stage,
            result.status, result.control, result.line_control,
            result.recovery_pulses);
    if (status || id[0] != '9' || id[1] != '1' || id[2] != '7' ||
        id[3] != 'S') {
        return;
    }
    uint8_t config = 0;
    status = ahv_twi0_probe_read(&io, 0x5d, 0x804d, &config, 1, &result);
    kprintf("AppleHV touch gate0: config_804d_status=%d value=%02x "
            "stage=%u twi_status=%02x recovery=%u\n", status, config,
            result.stage, result.status, result.recovery_pulses);
    /* 917S uses 0x8050..0x813e, not the GT911's 0x8047 config. The
     * separately sampled 0x804d above cannot establish 917S orientation. */
    uint8_t gt917s_config[AHV_GT917S_CONFIG_BYTES];
    for (uint32_t offset = 0; offset < sizeof(gt917s_config); offset += 16u) {
        uint32_t count = sizeof(gt917s_config) - offset;
        if (count > 16u) count = 16u;
        status = ahv_twi0_probe_read(&io, 0x5d,
                                     AHV_GT917S_CONFIG_BASE + offset,
                                     gt917s_config + offset, count, &result);
        if (status) {
            kprintf("AppleHV touch gate0: GT917S config read failed "
                    "offset=%u status=%d stage=%u twi_status=%02x\n",
                    offset, status, result.stage, result.status);
            return;
        }
    }
    AhvGt917sConfig parsed;
    if (!ahv_gt917s_parse_config(gt917s_config, sizeof(gt917s_config),
                                 &parsed)) {
        kprintf("AppleHV touch gate0: GT917S config parse failed\n");
        return;
    }
    kprintf("AppleHV touch gate0: GT917S config version=%02x "
            "xmax=%u ymax=%u max_contacts=%u switch1_8056=%02x "
            "x2y=%u checksum=%04x calculated=%04x valid=%u fresh=%02x\n",
            parsed.version, parsed.x_max, parsed.y_max,
            parsed.max_contacts, parsed.switch1,
            !!(parsed.switch1 & AHV_GT917S_CONFIG_X2Y),
            parsed.stored_checksum, parsed.calculated_checksum,
            parsed.checksum_ok, parsed.fresh);
#ifdef AHV_TOUCH_DELIVERY
    if (parsed.checksum_ok && parsed.x_max == AHV_GOODIX_PANEL_WIDTH &&
        parsed.y_max == AHV_GOODIX_PANEL_HEIGHT) {
        touch_twi_io = io;
        touch_backend_available = 1u;
        kprintf("AppleHV touch bridge: TWI0 polled contact path ready\n");
    }
#endif
}

int ahv_touch_backend_ready(void)
{
    touch_gate0_probe();
    return touch_backend_available != 0u;
}
#ifdef AHV_TOUCH_DELIVERY
static int touch_goodix_read(void *context, uint8_t address, uint16_t reg,
                             uint8_t *bytes, size_t length)
{
    AhvTwi0ProbeIO *io = (AhvTwi0ProbeIO *)context;
    if (address != AHV_GOODIX_I2C_ADDRESS || !bytes || !length ||
        length > AHV_GOODIX_MAX_FRAME_BYTES) return -1;
    for (size_t offset = 0; offset < length; offset += 16u) {
        uint32_t chunk = (uint32_t)(length - offset);
        if (chunk > 16u) chunk = 16u;
        AhvTwi0ProbeResult result;
        if (ahv_twi0_probe_read(io, address, (uint16_t)(reg + offset),
                                bytes + offset, chunk, &result)) return -1;
    }
    return 0;
}

static int touch_goodix_clear(void *context, uint8_t address, uint16_t reg,
                              const uint8_t *bytes, size_t length)
{
    if (address != AHV_GOODIX_I2C_ADDRESS ||
        reg != AHV_GOODIX_REG_COORD_STATUS ||
        !bytes || length != 1u || bytes[0] != 0u) return -1;
    AhvTwi0ProbeResult result;
    return ahv_twi0_gt917s_clear((AhvTwi0ProbeIO *)context, &result);
}

/* The three pinned ARM entry points below observe the real Z2 -> client
 * path. The old `enqueue` counter watches AppleARMSPIController commands,
 * not IODataQueue publications. Keep the original calls and return values. */
uint32_t ahv_z2_user_client_method_probe(void *client,
                                         const uint32_t *input,
                                         uint32_t *output)
{
    static uint32_t calls;
    uint32_t selector = input ? input[0] : 0xffffffffu;
    uint32_t result = ((uint32_t (*)(void *, const uint32_t *, uint32_t *))
                       (uintptr_t)AHV_Z2_USER_CLIENT_METHOD)(client, input, output);
    if (++calls <= 40u)
        kprintf("AppleHV Z2 client method: selector=%u result=%08x "
                "reply=%08x client=%08x queue=%08x count=%u\n",
                selector, result, output ? output[0] : 0xffffffffu,
                (uint32_t)(uintptr_t)client,
                client ? *(volatile uint32_t *)((uintptr_t)client + AHV_Z2_CLIENT_QUEUE_OFFSET) : 0u,
                calls);
    return result;
}

uint32_t ahv_z2_frame_consume_probe(void *driver,
                                    const uint8_t *payload, uint32_t length)
{
    static uint32_t calls;
    uint32_t registered = 0, enabled = 0, first = 0, first_flags = 0;
    for (uint32_t i = 0; i < AHV_Z2_CLIENT_COUNT; ++i) {
        uintptr_t slot = (uintptr_t)driver + AHV_Z2_CLIENTS_OFFSET + i * AHV_Z2_CLIENT_STRIDE;
        uint32_t client = *(volatile uint32_t *)slot;
        uint32_t flags = *(volatile uint32_t *)(slot + 4u);
        if (client) {
            ++registered;
            if (!first) { first = client; first_flags = flags; }
            if (flags & 1u) ++enabled;
        }
    }
    uint32_t result = ((uint32_t (*)(void *, const uint8_t *, uint32_t))
                       (uintptr_t)AHV_Z2_FRAME_CONSUME)(driver, payload, length);
    if (++calls <= 8u)
        kprintf("AppleHV Z2 dispatch: type=%02x body=%u result=%08x "
                "clients=%u enabled=%u first=%08x flags=%08x count=%u\n",
                payload && length ? payload[0] : 0u, length, result,
                registered, enabled, first, first_flags, calls);
    return result;
}

uint32_t ahv_z2_client_enqueue_probe(void *client,
                                     const uint8_t *payload, uint32_t length)
{
    static uint32_t calls;
    uint32_t queue = client ?
        *(volatile uint32_t *)((uintptr_t)client + AHV_Z2_CLIENT_QUEUE_OFFSET) : 0u;
    uint32_t result = ((uint32_t (*)(void *, const uint8_t *, uint32_t))
                       (uintptr_t)AHV_Z2_CLIENT_ENQUEUE)(client, payload, length);
    if (++calls <= 8u)
        kprintf("AppleHV Z2 client enqueue: client=%08x queue=%08x "
                "type=%02x body=%u result=%08x count=%u\n",
                (uint32_t)(uintptr_t)client, queue,
                payload && length ? payload[0] : 0u, length,
                result, calls);
    return result;
}

static void touch_client_gate_snapshot(void)
{
    if (!touch_spi_z2_driver) return;
    uintptr_t driver = (uintptr_t)touch_spi_z2_driver;
    uint32_t registered = 0, enabled = 0, first = 0, first_flags = 0;
    for (uint32_t i = 0; i < AHV_Z2_CLIENT_COUNT; ++i) {
        uintptr_t slot = driver + AHV_Z2_CLIENTS_OFFSET + i * AHV_Z2_CLIENT_STRIDE;
        uint32_t client = *(volatile uint32_t *)slot;
        uint32_t flags = *(volatile uint32_t *)(slot + 4u);
        if (client) {
            ++registered;
            if (!first) { first = client; first_flags = flags; }
            if (flags & 1u) ++enabled;
        }
    }
    kprintf("AppleHV Z2 client gate: registered=%u enabled=%u "
            "first=%08x flags=%08x lock=%08x\n", registered, enabled,
            first, first_flags,
            *(volatile uint32_t *)(driver + AHV_Z2_CLIENT_LOCK_OFFSET));
}

static void touch_delivery_poll(void)
{
#ifdef AHV_UI_REPLAY_POLL
    /* Disposable benchmark build: the caller owns the gesture table. Feed
     * the same Z2 packet/ack path as real contacts, before staging a frame. */
    ((void (*)(void *,uint32_t,uint32_t,volatile uint32_t *,volatile uint32_t *))
        (uintptr_t)AHV_UI_REPLAY_POLL)((void *)touch_spi_z2_driver,
        touch_frame_pending || touch_bridge.needs_full_end,touch_frames_read,
        &ahv_test_touch,&ahv_test_keys);
#endif
#ifdef AHV_TOUCH_SELFTEST
    /* Diagnostic-only single tap away from the lock-screen slider. Advance
     * only after the driver has read each packet, and leave the real Goodix
     * path untouched in production builds. */
    static uint32_t selftest_phase;
    if (selftest_phase == 0u && poll_count >= 2000u &&
        touch_spi_z2_driver && touch_spi_z2_running) {
        ahv_test_touch = 0x80000000u | (700u << 10) | 360u;
        selftest_phase = 1u;
        kprintf("AppleHV Z2 selftest: down\n");
    } else if (selftest_phase == 1u && touch_frames_read >= 1u) {
        ahv_test_touch = 1u;
        selftest_phase = 2u;
        kprintf("AppleHV Z2 selftest: up\n");
    } else if (selftest_phase == 2u && touch_frames_read >= 2u) {
        ahv_test_touch = 0u;
        selftest_phase = 3u;
        kprintf("AppleHV Z2 selftest: complete\n");
    }
#endif
    if ((!touch_twi_io.context && !ahv_test_touch) || touch_frame_pending ||
        !touch_spi_z2_driver || !touch_spi_z2_running) return;
    uintptr_t driver = (uintptr_t)touch_spi_z2_driver;
    uintptr_t source = *(volatile uint32_t *)(driver + AHV_Z2_SOURCE_OFFSET);
    if (!source || *(volatile uint32_t *)(source + AHV_Z2_SOURCE_OWNER_OFFSET) != driver ||
        *(volatile uint8_t *)(driver + AHV_Z2_READY_OFFSET) == 0u) return;
    uint32_t absolute_ticks[2];
    uptime(absolute_ticks);
    uint32_t timestamp_ms = ahv_touch_uptime_ms(
        ((uint64_t)absolute_ticks[1] << 32) | absolute_ticks[0]);
    size_t body = 0;
    if (!touch_bridge.needs_full_end) {
        AhvGoodixFrame frame;
        uint32_t synthetic = ahv_test_touch;
#ifdef AHV_TOUCH_REPLAY_LEVELS
        /* Keep the diagnostic level active until the next replay event. */
        if (synthetic) {
#else
        if (synthetic && synthetic != touch_last_test_value) {
#endif
            touch_last_test_value = synthetic;
            frame.count = (synthetic >> 31) & 1u;
            frame.keys = 0u;
            if (frame.count) {
                frame.contacts[0].id = 1u;
                frame.contacts[0].x = synthetic & 0x3ffu;
                frame.contacts[0].y = (synthetic >> 10) & 0x7ffu;
                frame.contacts[0].size = 20u;
            }
        } else {
            if (!touch_twi_io.context) return;
            AhvGoodixBus bus = {&touch_twi_io, touch_goodix_read,
                                touch_goodix_clear};
            AhvGoodixResult result = ahv_goodix_read_frame(&bus, &frame);
            if (result == AHV_GOODIX_NOT_READY) return;
            if (result != AHV_GOODIX_OK) {
                if (++touch_twi_errors <= 4u)
                    kprintf("AppleHV touch bridge: Goodix read error=%u "
                            "count=%u\n", (uint32_t)result,
                            touch_twi_errors);
                return;
            }
        }
        uint16_t old_mask = touch_bridge.active_mask;
        if (!ahv_touch_bridge_update(&touch_bridge, &frame, timestamp_ms,
                                     touch_frame, sizeof(touch_frame),
                                     &body)) return;
        for (uint8_t i = 0; i < frame.count; ++i) {
            uint16_t bit = (uint16_t)(1u << frame.contacts[i].id);
            if (!(old_mask & bit)) ++touch_contacts_down;
        }
        uint16_t released = old_mask & ~touch_bridge.active_mask;
        for (uint8_t id = 0; id < 16u; ++id) {
            if (released & (1u << id)) ++touch_contacts_up;
        }
        if (touch_frames_queued < 5u && frame.count) {
            kprintf("AppleHV touch bridge: contact id=%u x=%u y=%u "
                    "count=%u down=%u up=%u\n", frame.contacts[0].id,
                    frame.contacts[0].x, frame.contacts[0].y,
                    frame.count, touch_contacts_down, touch_contacts_up);
        }
    } else if (!ahv_touch_bridge_full_end(&touch_bridge, timestamp_ms,
                                           touch_frame,
                                           sizeof(touch_frame), &body)) {
        return;
    }
    touch_body_length = body;
    __asm__ volatile("dmb ish" ::: "memory");
    touch_frame_pending = 1u;
    ++touch_frames_queued;
    /* One short line per submitted frame; includes releases in the count.
     * The active mask distinguishes real simultaneous fingers from endings. */
    kprintf("AppleHV touch frame: seq=%u ms=%u contacts=%u active=%04x\n",
            touch_frames_queued, timestamp_ms, touch_frame[16],
            touch_bridge.active_mask);
    if (touch_frames_queued <= 5u) {
        kprintf("AppleHV Z2 ATN: signal source=%08x body=%u queued=%u\n",
                (uint32_t)source, (uint32_t)body, touch_frames_queued);
        kprintf("AppleHV Z2 frame: encoded prefix=%02x %02x %02x %02x "
                "%02x %02x %02x %02x body=%u\n",
                touch_frame[0], touch_frame[1], touch_frame[2],
                touch_frame[3], touch_frame[4], touch_frame[5],
                touch_frame[6], touch_frame[7], (uint32_t)body);
    }
    ((void (*)(void *, void *, int))(uintptr_t)AHV_Z2_NORMAL_INTERRUPT)(
        (void *)source, (void *)driver, 0);
}

static void touch_delivery_gate_probe(void)
{
    if (!touch_spi_z2_driver || poll_count % 250u) return;
    touch_client_gate_snapshot();
    uintptr_t driver = (uintptr_t)touch_spi_z2_driver;
    uintptr_t source = *(volatile uint32_t *)(driver + AHV_Z2_SOURCE_OFFSET);
    uint32_t owner = source ? *(volatile uint32_t *)(source + AHV_Z2_SOURCE_OWNER_OFFSET) : 0u;
    uint32_t state68 = *(volatile uint32_t *)(driver + AHV_Z2_STATE_OFFSET);
    uint8_t goodix_status = 0xffu;
    int goodix_read = -1;
    if (touch_twi_io.context) {
        AhvTwi0ProbeResult result;
        goodix_read = ahv_twi0_probe_read(&touch_twi_io, 0x5d, 0x814e,
                                          &goodix_status, 1u, &result);
    }
    kprintf("AppleHV touch gate: run=%u source=%08x owner=%08x "
            "state68=%08x twi=%u pending=%u goodix_rc=%d status=%02x "
            "queued=%u read=%u down=%u up=%u\n",
            touch_spi_z2_running, (uint32_t)source, owner, state68,
            !!touch_twi_io.context, touch_frame_pending, goodix_read,
            goodix_status, touch_frames_queued, touch_frames_read,
            touch_contacts_down, touch_contacts_up);
}
#endif
#endif

#ifdef AHV_SWP_RATE_PROBE
#ifndef AHV_SWP_STATS_VA
#error AHV_SWP_STATS_VA must be supplied by the linked SWP probe build
#endif
typedef struct {
    volatile uint32_t total;
    volatile uint32_t pc[4];
    volatile uint32_t hits[4];
    volatile uint32_t displaced;
} AhvSwpRate;
static uint32_t last_swp_total;

static void swp_rate_heartbeat(void)
{
    volatile AhvSwpRate *rate = (volatile AhvSwpRate *)(uintptr_t)
                                 AHV_SWP_STATS_VA;
    uint32_t psr;
    uint32_t total, pc = 0, hits = 0, displaced;
    /* The phone runs only CPU0. Keep the four-bin snapshot and reset in
     * one short IRQ-disabled section; UART printing follows after restore. */
    __asm__ volatile("mrs %0, cpsr\n\tcpsid i" : "=r"(psr) :: "memory");
    total = rate->total;
    displaced = rate->displaced;
    rate->displaced = 0;
    for (unsigned i = 0; i < 4; ++i) {
        if (rate->hits[i] > hits) {
            hits = rate->hits[i];
            pc = rate->pc[i];
        }
        rate->hits[i] = 0;
        rate->pc[i] = 0;
    }
    __asm__ volatile("msr cpsr_c, %0" :: "r"(psr) : "memory");
#ifdef AHV_UI_REPLAY_POLL
    uint64_t now = touch_counter(0);
    kprintf("AppleHV heartbeat SWP: per_sec=%u total=%u top_pc=%08x "
            "top_hits=%u displaced=%u tick=%08x%08x\n", total - last_swp_total,
            total, pc, hits, displaced,(uint32_t)(now>>32),(uint32_t)now);
#else
    kprintf("AppleHV heartbeat SWP: per_sec=%u total=%u top_pc=%08x "
            "top_hits=%u displaced=%u\n", total - last_swp_total,
            total, pc, hits, displaced);
#endif
    last_swp_total = total;
}
#endif

#ifdef AHV_BATTERY_POWER_PROBE
/* AXP803 datasheet: 0x78/79 battery voltage (1.1 mV/LSB), 0x7a/7b
 * charge current and 0x7c/7d discharge current (1 mA/LSB). These are
 * read-only samples; PH10 labels the actual panel-lamp state. */
static void battery_power_probe(uint32_t poll)
{
    static const uint8_t addresses[] = {
        0x00, 0x01, 0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x82
    };
    uint8_t values[sizeof(addresses)] = {0};
    if (!rsb || !pio) {
        kprintf("AppleHV battery probe: unavailable poll=%u rsb=%u pio=%u\n",
                poll, !!rsb, !!pio);
        return;
    }
    for (unsigned i = 0; i < sizeof(addresses); ++i) {
        if (!rsb_byte(0x8b, addresses[i], &values[i])) {
            ++rsb_errors;
            kprintf("AppleHV battery probe: read failed poll=%u reg=%02x\n",
                    poll, addresses[i]);
            return;
        }
    }
    uint32_t ph10 = !!(pio[0x90c / 4] & (1u << 10));
    uint32_t millivolts = (((uint32_t)values[2] << 4) |
                           (values[3] & 15u)) * 11u / 10u;
    uint32_t charge_ma = ((uint32_t)values[4] << 4) | (values[5] & 15u);
    uint32_t discharge_ma = ((uint32_t)values[6] << 4) | (values[7] & 15u);
    kprintf("AppleHV battery probe: poll=%u ph10=%u reg00=%02x reg01=%02x "
            "mv=%u charge_ma=%u discharge_ma=%u adc=%02x\n",
            poll, ph10, values[0], values[1], millivolts,
            charge_ma, discharge_ma, values[8]);
}
#endif

#ifdef AHV_NATIVE_BATTERY
static void battery_poll(void)
{
    AhvBatterySample s;
    if (!ahv_battery_sample(battery_read, NULL, &s)) {
        if (poll_count % 250u == 0u)
            kprintf("AppleHV battery: invalid sample; retaining previous status\n");
        return;
    }
    int published = ahv_battery_publish(button_service, &s);
    if (published == 2 || poll_count % AHV_BATTERY_LOG_POLL == 0u) {
        uint32_t time[2]; uptime(time);
        int32_t temperatures[3] = {-1, -1, -1};
        /* CCU THS module gate must be live before any sensor access. */
        if (ths && pio && (pio[0x74 / 4] & (1u << 31)) &&
            (pio[0x68 / 4] & pio[0x2d0 / 4] & (1u << 8))) {
            uint32_t control = ths[0x40 / 4];
            for (unsigned i = 0; i < 3; ++i) {
                uint32_t raw = ths[(0x80 / 4) + i] & 0xfffu;
                uint32_t cal = (ths[(0x74 / 4) + i / 2] >> ((i % 2) * 16)) & 0xfffu;
                if ((control & (1u << i)) && raw && cal)
                    temperatures[i] = 260890 - (int32_t)raw * 117;
            }
        }
        kprintf("AppleHV battery: ms=%u published=%u pct=%u present=%u "
                "external=%u capable=%u charging=%u mv=%u va=%u ca=%u "
                "charge_ma=%u discharge_ma=%u limit_ma=%u reg00=%02x "
                "reg01=%02x reg30=%02x reg35=%02x ph10=%u temp_mc=%d/%d/%d\n",
                ahv_touch_uptime_ms(((uint64_t)time[1] << 32) | time[0]),
                published, s.percent, s.present, s.external, s.capable, s.charging,
                s.millivolts, s.voltage_valid, s.current_valid, s.charge_ma,
                s.discharge_ma, s.limit_ma, s.source, s.mode, s.vbus_control,
                s.limit_control, pio ? !!(pio[0x90c / 4] & (1u << 10)) : 0u,
                temperatures[0], temperatures[1], temperatures[2]);
    }
}
#endif

static AhvScreenshotChord screenshot_chord;

static int dispatch_hid(void *context, uint32_t page, uint32_t usage, int pressed)
{
    (void)context;
    if (!button_service) {
        return 0;
    }
    uint32_t time[2];
    uptime(time);
    uintptr_t vtable = *(uintptr_t *)button_service;
    KeyboardEvent send = *(KeyboardEvent *)(vtable + AHV_INPUT_BUTTON_EVENT_SLOT);
    if (!send || (uintptr_t)send != AHV_INPUT_HID_EVENT) {
        ++hid_errors;
        return 0;
    }
    send(button_service, time[0], time[1], page, usage,
         (uint32_t)pressed, 0);
    kprintf("AppleHV button: usage=%02x down=%u page=%02x\n", usage,
            (uint32_t)pressed, page);
    return 1;
}

static int dispatch(void *context, AhvButton button, int pressed)
{
    if (button == AHV_BUTTON_SCREENSHOT) {
        if (pressed) ahv_screenshot_chord_request(&screenshot_chord,
                                                  AHV_INPUT_SCREENSHOT_MODE);
        return 1;
    }
    uint32_t usage = button == AHV_BUTTON_POWER ? 0x30u :
                     button == AHV_BUTTON_HOME ? 0x40u : 0u;
    if (!usage) return 0;
    if (ahv_screenshot_chord_holds(&screenshot_chord, button)) return 1;
    if (screenshot_chord.mode == AHV_SCREENSHOT_HOME_RINGER && button == AHV_BUTTON_HOME &&
        (screenshot_chord.phase == 2 || screenshot_chord.phase == 3)) pressed = 1;
    return dispatch_hid(context, 0x0cu, usage, pressed);
}

static void arm_poll(void)
{
#ifdef AHV_INPUT_TRIAL_ADMISSION
    if(ahv_input_trial_may_rearm())return;
#endif
    interval_deadline(40, 1000000, &deadline);
    enter_delayed(poll_call, (uint32_t)deadline, (uint32_t)(deadline >> 32));
}

#ifdef AHV_INPUT_TRIAL_ADMISSION
static void button_poll_body(void *,void *);
static void button_poll(void *param0,void *param1)
{
    if(ahv_input_trial_callback_enter())return;
    button_poll_body(param0,param1);
    int rc=ahv_input_trial_leave();
    if(rc)((Print)(uintptr_t)AHV_INPUT_PANIC)("AppleHV input trial acknowledgement failed error=%d",rc);
}
static void button_poll_body(void *param0,void *param1)
#else
static void button_poll(void *param0, void *param1)
#endif
{
    (void)param0;
    (void)param1;
#ifdef AHV_USB_INPUT_SOURCE_MA
    if (native_power_stopping) return;
#endif
    ++poll_count;
#ifdef AHV_HARDWARE_TRIAL_RUN
    if(poll_count==300u) hardware_trial_run();
#endif
#ifdef AHV_HARDWARE_TRIAL_POLL
#ifndef AHV_HARDWARE_TRIAL_RUN
#error Periodic trial entry requires the guarded initial trial entry
#endif
    if(hardware_trial_checked && poll_count>=300u) {
#ifdef AHV_INPUT_TRIAL_ADMISSION
        int rc=((int (*)(void))(uintptr_t)AHV_HARDWARE_TRIAL_POLL)();
        ahv_input_trial_poll_result(rc);
#else
        (void)((int (*)(void))(uintptr_t)AHV_HARDWARE_TRIAL_POLL)();
#endif
    }
#endif
#ifdef AHV_RESTART_TRACE_ENTRY
    if(poll_count==AHV_RESTART_TRACE_TRIGGER_POLLS) {
        if(trial_crc(AHV_RESTART_TRACE_BASE,AHV_RESTART_TRACE_BYTES)!=
           AHV_RESTART_TRACE_CRC32) {
            ((Print)(uintptr_t)AHV_INPUT_PANIC)("AppleHV restart trace payload guard failed");
            return;
        }
        int rc=((int (*)(void))(uintptr_t)AHV_RESTART_TRACE_ENTRY)();
        if(rc) {
            ((Print)(uintptr_t)AHV_INPUT_PANIC)("AppleHV restart request failed error=%d",rc);
            return;
        }
    }
#endif
#ifdef AHV_USB_INPUT_SOURCE_MA
    native_power_poll();
#endif
#ifdef AHV_CAMERA_GATE0
    if (poll_count == 350u)
        ((CameraProbe)(uintptr_t)AHV_CAMERA_PROBE_VA)(rsb, kprintf, map_io, map_device);
#endif
#ifdef AHV_SPINLOCK_PATCH_POLL
    if (poll_count >= 500u && poll_count % 25u == 0u)
        ((void (*)(void))(uintptr_t)AHV_SPINLOCK_PATCH_POLL)();
#endif
#ifdef AHV_NATIVE_BATTERY
    if (poll_count % 25u == 0u) battery_poll();
#endif
#ifdef AHV_WDOG_RECOVERY
    if (poll_count % 25u == 0u) {
#ifdef AHV_REBOOT_STATUS_VA
        if (!recovery_wdog_shutdown_noted &&
            *(volatile const uint32_t *)(uintptr_t)AHV_REBOOT_STATUS_VA == 2u) {
            recovery_wdog_shutdown_noted = 1u;
            kprintf("AppleHV watchdog recovery: BSD reboot started; "
                    "IRQ petting stopped\n");
        }
#endif
    }
#ifdef AHV_WDOG_TEST_PANIC
    if (poll_count == 250u && ahv_recovery_wdog_irq_page) {
        kprintf("AppleHV watchdog recovery: deliberate QEMU panic after IRQ pets=%u\n",
                ahv_recovery_wdog_irq_pets);
        ((void (*)(const char *))(uintptr_t)AHV_INPUT_PANIC)(
            "AppleHV deliberate QEMU panic");
    }
#endif
#if defined(AHV_WDOG_TEST_SHUTDOWN_STALL) && defined(AHV_REBOOT_STATUS_VA)
    if (poll_count == 250u && ahv_recovery_wdog_irq_page) {
        kprintf("AppleHV watchdog recovery: deliberate QEMU BSD stall\n");
        *(volatile uint32_t *)(uintptr_t)AHV_REBOOT_STATUS_VA = 2u;
    }
#endif
#endif
#ifdef AHV_SWP_RATE_PROBE
    if (poll_count % 25u == 0) {
        swp_rate_heartbeat();
    }
#endif
#ifdef AHV_TOUCH_GATE0
#ifdef AHV_Z2_TEST_UNKNOWN_QEMU
    if (poll_count == 250u) {
        static const uint8_t unknown_command[16] = {0xee};
        static const uint32_t no_completion[3] = {0};
        touch_spi_z2_nub = &state;
        uint32_t result = (uint32_t)ahv_touch_spi_wrapper_observe(
            &state, (uintptr_t)unknown_command, sizeof(unknown_command),
            0u, AHV_Z2_CALLER_SHORT_ACK, no_completion);
        kprintf("AppleHV Z2 SPI: QEMU unanswered-transfer result=%u\n",
                result);
    }
#endif
    if (poll_count == 125u) {
        touch_gate0_probe();
    }
#ifdef AHV_TOUCH_DELIVERY
    if (poll_count >= 125u) {
        touch_delivery_gate_probe();
        touch_delivery_poll();
    }
#endif
    if (touch_spi_z2_driver && !touch_spi_z2_source_logged &&
        poll_count % 25u == 0u) {
        uintptr_t driver = (uintptr_t)touch_spi_z2_driver;
        uintptr_t source = *(volatile uint32_t *)(driver + AHV_Z2_SOURCE_OFFSET);
        if (source) {
            touch_spi_z2_source_logged = 1u;
            kprintf("AppleHV Z2 ATN: driver=%08x source=%08x "
                    "owner=%08x firmware=%u\n", (uint32_t)driver,
                    (uint32_t)source,
                    *(volatile uint32_t *)(source + AHV_Z2_SOURCE_OWNER_OFFSET),
                    *(volatile uint8_t *)(driver + AHV_Z2_READY_OFFSET));
        }
    }
    if (poll_count % 250u == 0 && poll_count <= 3000u) {
        kprintf("AppleHV touch SPI: polls=%u transfer=%u mt=%u enqueue=%u "
                "caller=%08x upper=%08x nub=%08x "
                "core=%08x/%08x/%08x/%08x/%08x/%08x "
                "wrapper=%08x/%08x/%08x/%08x/%08x/%08x "
                "completion=%08x/%08x/%08x\n",
                poll_count, touch_spi_transfers, touch_spi_mt_transfers,
                touch_spi_enqueues, touch_spi_last_caller,
                touch_spi_wrapper_caller, touch_spi_last_nub,
                touch_spi_core_args[0], touch_spi_core_args[1],
                touch_spi_core_args[2], touch_spi_core_args[3],
                touch_spi_core_args[4], touch_spi_core_args[5],
                touch_spi_wrapper_args[0], touch_spi_wrapper_args[1],
                touch_spi_wrapper_args[2], touch_spi_wrapper_args[3],
                touch_spi_wrapper_args[4], touch_spi_wrapper_args[5],
                touch_spi_last_completion[0], touch_spi_last_completion[1],
                touch_spi_last_completion[2]);
#ifdef AHV_TOUCH_RESPONDER
        kprintf("AppleHV Z2 SPI: ack=%u short_ack=%u raw_bootload=%u "
                "raw_upper=%08x followups=%u last_caller=%08x\n",
                touch_spi_z2_ack_count, touch_spi_z2_short_ack_count,
                touch_spi_z2_raw_bootload_count,
                touch_spi_z2_raw_upper_caller, touch_spi_z2_next_count,
                touch_spi_z2_next_caller);
#endif
    }
#endif
    uint8_t pek = 0;
    if (rsb) {
        if (rsb_byte(0x8b, PEK_IRQ_STATUS, &pek)) {
            uint8_t relevant = pek & 0x78u;
            if (relevant) {
                if (rsb_byte(0x4e, PEK_IRQ_STATUS, &relevant)) {
                    if (ahv_physical_buttons_pek(&state, relevant) !=
                        AHV_BUTTONS_OK) {
                        ++hid_errors;
                    }
                } else {
                    ++rsb_errors;
                }
            }
        } else {
            ++rsb_errors;
        }
    }
    if (lradc) {
        uint32_t status = lradc[0x08 / 4] &
                          (AHV_LRADC_KEYDOWN | AHV_LRADC_KEYUP);
        if (status) {
            uint32_t data = lradc[0x0c / 4] & 0x3fu;
            lradc[0x08 / 4] = status;
            if (ahv_physical_buttons_lradc(&state, status, data) !=
                AHV_BUTTONS_OK) {
                ++hid_errors;
            }
        }
    }
    if (poll_count % 5u == 0 && !ahv_screenshot_chord_tick(
            &screenshot_chord,
            !!(state.logical.delivered & (1u << AHV_BUTTON_HOME)),
            !!(state.logical.delivered & (1u << AHV_BUTTON_POWER)),
            dispatch_hid, NULL)) {
        ++hid_errors;
    }
#ifdef AHV_AUTO_WAKE_PROBE
    /* Disposable, build-selected physical display diagnostic. The pulse
     * enters the same HID dispatch as a brief PEK tap; production builds
     * leave this entirely absent. At 40 ms polls it starts about 60 s after
     * native button service startup, after the observed idle blank. */
#ifdef AHV_AUTO_WAKE_REPEAT
    uint32_t wake_poll = poll_count % 1500u;
#else
    uint32_t wake_poll = poll_count;
#endif
    if (wake_poll == 1500u
#ifdef AHV_AUTO_WAKE_REPEAT
        || wake_poll == 0u
#endif
       ) {
        ahv_test_keys = 1u;
        kprintf("AppleHV button: diagnostic Power pulse down\n");
    } else if (wake_poll == 1501u
#ifdef AHV_AUTO_WAKE_REPEAT
               || wake_poll == 1u
#endif
              ) {
        ahv_test_keys = 0u;
        kprintf("AppleHV button: diagnostic Power pulse up\n");
    }
#endif
    if (ahv_physical_buttons_inject(&state, ahv_test_keys & 7u) !=
        AHV_BUTTONS_OK) {
        ++hid_errors;
    }
#ifdef AHV_BATTERY_POWER_PROBE
    if (poll_count >= 1000u && poll_count <= 3300u &&
        poll_count % 100u == 0) {
        battery_power_probe(poll_count);
    }
#endif
    arm_poll();
}

/* The native poller replaces AppleM68Buttons' Samsung GPIO start. Return
 * success only for the selected native HID object and a live thread call. */
#ifdef AHV_INPUT_TRIAL_ADMISSION
static uint32_t button_ready_body(void *self)
#else
uint32_t ahv_native_button_ready(void *self)
#endif
{
    ahv_ready_values[0] = (uint32_t)(uintptr_t)self;
    ahv_ready_values[1] = self ? *(uintptr_t *)self : 0;
    ahv_ready_values[2] = self ? *(uint32_t *)((uintptr_t)self +
                                      AHV_INPUT_BUTTON_COUNT_OFFSET) : 0;
    if (button_service) {
        return 1;
    }
    if (!self || *(uintptr_t *)self != AHV_INPUT_BUTTON_VTABLE) {
        return 0;
    }
#ifdef AHV_FINAL_RESET_PREPARE
    if(trial_crc(AHV_FINAL_RESET_BASE,AHV_FINAL_RESET_BYTES)!=AHV_FINAL_RESET_CRC32 ||
       ((int (*)(void))(uintptr_t)AHV_FINAL_RESET_PREPARE)()!=0) {
        kprintf("AppleHV final reset: payload or Device mapping unavailable\n");
        return 0;
    }
#endif
    *(uint32_t *)((uintptr_t)self + AHV_INPUT_BUTTON_COUNT_OFFSET) = 2u;
    if (ahv_physical_buttons_init(&state, dispatch, NULL) != AHV_BUTTONS_OK) {
        return 0;
    }
    button_service = self;
#ifndef AHV_QEMU_ONLY
    native_rsb_map();
    volatile uint32_t *adc_page = device_page(LRADC_PAGE);
    if (adc_page) {
        lradc = adc_page + LRADC_OFFSET / 4;
        lradc[0x04 / 4] = 0;  /* polling, no LRADC IRQ */
        lradc[0] = 0x02000141; /* 4-ms samples, channel 0, enabled */
        __asm__ volatile("dsb sy" ::: "memory");
    }
#if defined(AHV_BATTERY_POWER_PROBE) || defined(AHV_NATIVE_BATTERY)
    pio = device_page(0x01c20000);
#endif
#ifdef AHV_NATIVE_BATTERY
    ths = device_page(0x01c25000);
#endif
#endif
    poll_call = allocate_call(button_poll, NULL);
#ifdef AHV_INPUT_TRIAL_ADMISSION
    if(poll_call && ahv_input_trial_call_owned(poll_call,(uintptr_t)button_poll))return 0;
#endif
    if (poll_call) {
#ifdef AHV_WDOG_RECOVERY
        recovery_wdog_arm();
#endif
        arm_poll();
    } else {
        button_service = NULL;
    }
    kprintf("AppleHV button: native start original=%u rsb=%u lradc=%u poll=%u\n",
            ahv_start_original_returned, !!rsb, !!lradc, !!poll_call);
    return !!poll_call;
}
#ifdef AHV_INPUT_TRIAL_ADMISSION
uint32_t ahv_native_button_ready(void *self)
{
    if(ahv_input_trial_ready_enter(AHV_INPUT_TRIAL_BUILD,
                                  AHV_INPUT_TRIAL_KERNEL_SHA256,self))return 0;
    uint32_t ready=button_ready_body(self);
    if(!ready)ahv_input_trial_operation_result(AHV_INPUT_TRIAL_STATE);
    int rc=ahv_input_trial_ready_leave();
    if(rc)((Print)(uintptr_t)AHV_INPUT_PANIC)("AppleHV input trial ready acknowledgement failed error=%d",rc);
    return rc?0:ready;
}
#endif
