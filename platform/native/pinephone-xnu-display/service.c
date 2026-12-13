/* SPDX-License-Identifier: MIT
 * Experimental original single-surface XNU scanout service logic.
 * Firmware calls, symbols, and physical addresses are injected by the caller.
 */
#include "service.h"

#include "display.h"

#include <stddef.h>

#if defined(AHV_DISPLAY_PERF) && AHV_DISPLAY_PERF
#include "perf.h"
#endif

#define WORD(object, offset) \
    (*(uint32_t *)((uint8_t *)(object) + (offset)))
#define BYTE(object, offset) \
    (*(uint8_t *)((uint8_t *)(object) + (offset)))
#define DISPLAY_LOG(...) \
    (bindings()->log(__VA_ARGS__))
#if defined(__arm__)
#define DISPLAY_MEMORY_BARRIER() \
    __asm__ volatile("dsb sy" ::: "memory")
#else
#define DISPLAY_MEMORY_BARRIER() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#endif

static uintptr_t scanout;
static uint32_t starts;
static uint32_t queries;
static uint32_t completed;
static uint32_t rejected;
static void *frame_timer;
static uint32_t timer_armed;
static uint32_t ticks;
static uint32_t notifications;
static uint32_t graphics_console_claimed;
static uint32_t panel_cleared;
static uint32_t backlight_level;
static uint32_t backlight_blanked;
static void *blank_fade_swap;
static uint32_t blank_fade_start_tick;
static uint32_t blank_fade_step;
#define BLANK_FADE_TICKS 60u
#define BLANK_FADE_STEPS 50u

static const AhvDisplayServiceBindings *bindings(void)
{
    return &ahv_display_service_bindings;
}

#if defined(AHV_DISPLAY_PERF) && AHV_DISPLAY_PERF
/* Trial-only elapsed measurements. These do not imply hardware VBlank or
 * isolate compositor CPU time from IPC, scheduling and idle intervals. */
enum { PERF_TOTAL, PERF_SOURCE, PERF_EXPAND, PERF_SYNC, PERF_COMPLETE,
       PERF_GAP, PERF_LOG, PERF_METRICS };
static AhvDisplayPerfSamples perf_samples[PERF_METRICS];
static uint64_t perf_previous_end;
static uint32_t perf_previous_valid, perf_fingerprint, perf_fingerprint_valid;
static uint32_t perf_source_frames, perf_changed_samples, perf_reports;
static uint32_t perf_last_report_count;
static uint32_t perf_interleaved_gaps;

static uint64_t perf_counter(void)
{
#if defined(__arm__)
    uint32_t lo, hi;
    __asm__ volatile("isb\n\tmrrc p15, 0, %0, %1, c14"
                     : "=r"(lo), "=r"(hi) : : "memory");
    return ((uint64_t)hi << 32) | lo;
#else
    /* Deterministic counter supplied only by the native-host fixture. */
    extern uint64_t ahv_display_perf_test_counter(void);
    return ahv_display_perf_test_counter();
#endif
}

static uint32_t perf_frequency(void)
{
#if defined(__arm__)
    uint32_t hz;
    __asm__ volatile("mrc p15, 0, %0, c14, c0, 0" : "=r"(hz));
    return hz;
#else
    extern uint32_t ahv_display_perf_test_frequency(void);
    return ahv_display_perf_test_frequency();
#endif
}

static void perf_reset(void)
{
    for (unsigned i = 0; i < PERF_METRICS; ++i)
        ahv_display_perf_reset(&perf_samples[i]);
    perf_previous_valid = perf_fingerprint_valid = 0;
    perf_source_frames = perf_changed_samples = perf_reports = 0;
    perf_last_report_count = 0;
    perf_interleaved_gaps = 0;
}

static void perf_report(int final)
{
    uint32_t frames = perf_samples[PERF_TOTAL].count;
    if (!frames || frames == perf_last_report_count || perf_reports == 4u ||
        (!final && frames != 4u && (frames & 63u))) return;
    static const char *const names[PERF_METRICS] = {
        "total", "source", "expand", "sync", "complete", "gap", "log"
    };
    uint64_t begin = perf_counter();
    ++perf_reports;
    perf_last_report_count = frames;
    bindings()->log("AppleHV display perf: frames=%u source_frames=%u "
        "sampled_changes=%u hz=%u report=%u final=%u interleaved=%u\n",
        frames, perf_source_frames, perf_changed_samples, perf_frequency(),
        perf_reports, !!final, perf_interleaved_gaps);
    for (unsigned i = 0; i < PERF_METRICS; ++i) {
        const AhvDisplayPerfSamples *s = &perf_samples[i];
        uint64_t min = s->count ? s->min : 0;
        bindings()->log("AppleHV display perf %s: n=%u sum=%08x:%08x "
            "min=%08x:%08x max=%08x:%08x\n", names[i], s->count,
            (uint32_t)(s->sum >> 32), (uint32_t)s->sum,
            (uint32_t)(min >> 32), (uint32_t)min,
            (uint32_t)(s->max >> 32), (uint32_t)s->max);
    }
    uint64_t end = perf_counter();
    /* The current log's elapsed cost appears in the following report. */
    ahv_display_perf_sample(&perf_samples[PERF_LOG], begin, end, end - begin);
}
#endif

static const AhvDisplayServiceLayout legacy_layout = {
    .power_requested = 0x1c0, .power_visible = 0x1c4,
    .power_active = 0x1c8, .power_scanout = 0x1cc,
    .default_surface = 0x180, .current_swap = 0x160, .swap_queue = 0x164,
    .previous_surface = 0xf0, .background_color = 0x15c,
    .frame_listeners = 0x174, .frame_times = 0x198,
    .surface_allocated = 0x15, .surface_width = 0x38,
    .surface_height = 0x3c, .surface_stride = 0x40,
    .surface_format = 0x48, .surface_length = 0x50,
    .surface_descriptor = 0x20, .setup_source_rect = 0,
    .global_surface_property = "IOCSBufferGlobal",
};

static const AhvDisplayServiceLayout *layout(void)
{
    const AhvDisplayServiceLayout *selected = bindings()->layout;
    return selected ? selected : &legacy_layout;
}

static uint32_t visible_backlight_level(uint32_t requested)
{
    uint32_t floor = bindings()->minimum_visible_backlight_level;
    return floor + (requested * (1000u - floor) + 500u) / 1000u;
}

static __attribute__((noreturn)) void fail(const char *message)
{
    const AhvDisplayServiceBindings *b = bindings();
    if (b->panic != 0) {
        b->panic(message);
    }
    for (;;) {
        __asm__ volatile("" ::: "memory");
    }
}

int ahv_display_service_memory_ranges_valid(uintptr_t scanout_address,
                                            uintptr_t default_address,
                                            uint32_t length)
{
    return ahv_display_service_memory_ranges_valid_lengths(
        scanout_address, length, default_address, length);
}

int ahv_display_service_memory_ranges_valid_lengths(
    uintptr_t scanout_address, uint32_t scanout_length,
    uintptr_t default_address, uint32_t default_length)
{
    const uint64_t physical_limit = (uint64_t)UINT32_MAX + 1u;
    const uintptr_t page_mask = 0xfffu;
    if (scanout_address == 0 || default_address == 0 ||
        scanout_length == 0 || default_length == 0 ||
        (scanout_address & page_mask) != 0 ||
        (default_address & page_mask) != 0 ||
        (scanout_length & page_mask) != 0 ||
        (default_length & page_mask) != 0) {
        return 0;
    }
#if UINTPTR_MAX > UINT32_MAX
    if (scanout_address > UINT32_MAX || default_address > UINT32_MAX) {
        return 0;
    }
#endif
    uint64_t scanout_end = (uint64_t)scanout_address + scanout_length;
    uint64_t default_end = (uint64_t)default_address + default_length;
    return scanout_end <= physical_limit && default_end <= physical_limit &&
           (scanout_end <= default_address || default_end <= scanout_address);
}

static int bindings_are_complete(void)
{
    const AhvDisplayServiceBindings *b = bindings();
    uint32_t panel_width = b->panel_width ? b->panel_width : b->width;
    uint32_t panel_height = b->panel_height ? b->panel_height : b->height;
    uint32_t panel_stride = b->panel_stride_bytes ?
                            b->panel_stride_bytes : b->stride_bytes;
    uint32_t surface_length = b->default_surface_length ?
                              b->default_surface_length : b->scanout_length;
    int physical_panel = b->panel_width || b->panel_height ||
                         b->panel_stride_bytes || b->default_surface_length;
    return b->minimum_visible_backlight_level <= 1000u &&
           b->log != 0 && b->panic != 0 && b->map_physical != 0 &&
           b->timer_create != 0 && b->get_work_loop != 0 &&
           b->work_loop_add_event_source != 0 &&
           b->work_loop_remove_event_source != 0 &&
           b->event_source_enable != 0 && b->timer_cancel != 0 &&
           b->timer_arm != 0 && b->release_object != 0 &&
           b->dictionary_create != 0 && b->dictionary_set != 0 &&
           b->create_global_surface != 0 &&
           b->create_physical_descriptor != 0 &&
           b->surface_descriptor != 0 && b->descriptor_length != 0 &&
           b->descriptor_read_bytes != 0 && b->complete_swap != 0 &&
           b->software_frame_tick != 0 &&
           b->software_frame_notify != 0 &&
           b->claim_graphics_console != 0 &&
           b->restore_text_console != 0 &&
           b->global_surface_true_slot != 0 &&
           layout()->global_surface_property != 0 &&
           ahv_display_service_memory_ranges_valid_lengths(
               b->scanout_physical_address, b->scanout_length,
               b->default_surface_physical_address, surface_length) &&
           b->width == 320 && b->height == 480 &&
           b->stride_bytes == b->width * 4u &&
           (uint64_t)b->scanout_length >=
               (uint64_t)panel_stride * panel_height &&
           (uint64_t)surface_length >=
               (uint64_t)b->stride_bytes * b->height &&
           (!physical_panel || (b->panel_width == 720u &&
             b->panel_height == 1440u &&
             b->panel_stride_bytes == 2880u &&
             b->default_surface_length == 0x96000u &&
             b->sync_scanout != 0 && b->set_backlight_level != 0)) &&
           panel_stride == panel_width * 4u &&
           panel_width >= b->width * (physical_panel ? 2u : 1u) &&
           panel_height >= b->height * (physical_panel ? 2u : 1u) &&
           b->timer_delay_microseconds != 0 &&
           b->frame_elapsed_nanoseconds != 0;
}

static void arm_timer(void)
{
    const AhvDisplayServiceBindings *b = bindings();
    if (b->timer_arm(b->context, frame_timer,
                     b->timer_delay_microseconds) != 0) {
        fail("AppleHV display: timer arm failed");
    }
}

int ahv_display_service_start_body(void *self, void *provider)
{
#if defined(AHV_DISPLAY_PERF) && AHV_DISPLAY_PERF
    perf_reset();
#endif
    const AhvDisplayServiceBindings *b = bindings();
    (void)provider;
    if (!bindings_are_complete()) {
        fail("AppleHV display: incomplete binding table");
    }
    if (starts++) {
        fail("AppleHV display: multiple providers");
    }

    scanout = b->map_physical(b->context, b->scanout_physical_address,
                              b->scanout_length);
    if (!scanout) {
        return 0;
    }
    panel_cleared = 0;
    backlight_level = visible_backlight_level(500u);
    backlight_blanked = 0;
    blank_fade_swap = 0;
    if (b->panel_width && b->set_backlight_level(b->context,
                                                 backlight_level) != 0) {
        DISPLAY_LOG("AppleHV display: initial backlight level failed\n");
        return 0;
    }
    frame_timer = b->timer_create(b->context, self, native_display_tick);
    if (!frame_timer) {
        return 0;
    }
    void *loop = b->get_work_loop(b->context, self);
    if (loop == 0 ||
        b->work_loop_add_event_source(b->context, loop, frame_timer) != 0) {
        return 0;
    }
    b->event_source_enable(b->context, frame_timer);

    /* Base console handoff is deliberately disabled; scanout is fixed. */
    BYTE(self, 0x61) = 0;
    WORD(self, layout()->power_requested) = 1;
    WORD(self, layout()->power_visible) = 1;
    WORD(self, layout()->power_active) = 1;
    WORD(self, layout()->power_scanout) = 1;
    if (b->publish_backlight &&
        b->publish_backlight(b->context, self, 500u) != 0) {
        DISPLAY_LOG("AppleHV display: backlight discovery failed\n");
        return 0;
    }
    DISPLAY_LOG("AppleHV display: native provider=%p scanout=%x\n",
                 self, (uint32_t)scanout);
    return 1;
}

void ahv_display_service_stop_body(void *self, void *provider)
{
#if defined(AHV_DISPLAY_PERF) && AHV_DISPLAY_PERF
    perf_report(1);
    perf_previous_valid = 0;
#endif
    const AhvDisplayServiceBindings *b = bindings();
    (void)provider;
    WORD(self, layout()->power_active) = 0;
    if (b->panel_width && b->set_backlight_level != 0 &&
        b->set_backlight_level(b->context, 0) != 0) {
        DISPLAY_LOG("AppleHV display: stop backlight off failed\n");
    }
    backlight_blanked = 1;
    blank_fade_swap = 0;
    if (b->release_backlight) b->release_backlight(b->context);
    timer_armed = 0;
    if (frame_timer != 0) {
        b->timer_cancel(b->context, frame_timer);
        void *loop = b->get_work_loop(b->context, self);
        if (loop != 0) {
            (void)b->work_loop_remove_event_source(b->context, loop,
                                                   frame_timer);
        }
        b->release_object(b->context, frame_timer);
        frame_timer = 0;
    }
    if (graphics_console_claimed) {
        b->restore_text_console(b->context);
        graphics_console_claimed = 0;
    }
    DISPLAY_LOG("AppleHV display: provider stopped\n");
}

void ahv_display_service_setup_body(void *self)
{
    const AhvDisplayServiceBindings *b = bindings();
    void *dict = b->dictionary_create(b->context, 1, 0);
    if (dict == 0) {
        fail("AppleHV display: dictionary allocation");
    }
    const void *global_true = *b->global_surface_true_slot;
    int ok = global_true != 0 &&
             b->dictionary_set(b->context, dict, layout()->global_surface_property,
                               global_true);
    if (!ok) {
        fail("AppleHV display: global property");
    }

    void *root = (void *)(uintptr_t)WORD(self, 0x54);
    void *surface = b->create_global_surface(b->context, root, dict);
    b->release_object(b->context, dict);
    if (surface == 0) {
        fail("AppleHV display: global surface allocation");
    }
    void *descriptor = b->create_physical_descriptor(
        b->context, b->default_surface_physical_address,
        b->default_surface_length ? b->default_surface_length : b->scanout_length,
        b->physical_descriptor_direction);
    if (descriptor == 0) {
        fail("AppleHV display: physical descriptor allocation");
    }

    BYTE(surface, layout()->surface_allocated) = 1;
    WORD(surface, layout()->surface_format) = 0x42475241;
    WORD(surface, layout()->surface_width) = b->width;
    WORD(surface, layout()->surface_height) = b->height;
    WORD(surface, layout()->surface_stride) = b->stride_bytes;
    WORD(surface, layout()->surface_length) = b->default_surface_length ?
                          b->default_surface_length : b->scanout_length;
    WORD(surface, layout()->surface_descriptor) = (uintptr_t)descriptor;
    WORD(self, 0x64) = b->width;
    WORD(self, 0x68) = b->height;
    WORD(self, 0xdc) = 0xffffffffu;
    WORD(self, 0xe0) = 0xffffffffu;
    WORD(self, layout()->default_surface) = (uintptr_t)surface;
    WORD(self, 0xac) = 0;
    WORD(self, 0xb0) = 0;
    WORD(self, 0xb4) = b->width;
    WORD(self, 0xb8) = b->height;
    if (layout()->setup_source_rect) {
        uint32_t offset = layout()->setup_source_rect;
        WORD(self, offset) = 0;
        WORD(self, offset + 4u) = 0;
        WORD(self, offset + 8u) = b->width;
        WORD(self, offset + 12u) = b->height;
    }
    WORD(self, 0x6c) = 0;
    WORD(self, 0x70) = WORD(surface, 8);
    WORD(self, 0x74) = 0;
    WORD(self, 0x78) = 0;
    DISPLAY_LOG("AppleHV display: surface=%p id=%u descriptor=%p size=%ux%u stride=%u\n",
                surface, WORD(surface, 8), descriptor, b->width, b->height,
                b->stride_bytes);
}

uint32_t ahv_display_service_default_body(void *self)
{
    void *surface = (void *)(uintptr_t)WORD(self, layout()->default_surface);
    uint32_t id = surface != 0 ? WORD(surface, 8) : 0;
    if (queries++ < 8) {
        DISPLAY_LOG("AppleHV display: default-surface query id=%u\n", id);
    }
    return id;
}

int ahv_display_service_register_write_body(void *self, uint32_t reg,
                                            uint32_t value)
{
    (void)self;
    (void)reg;
    (void)value;
    return (int)bindings()->unsupported_register_status;
}

int ahv_display_service_register_read_body(void *self, uint32_t reg,
                                           uint32_t *value)
{
    (void)self;
    (void)reg;
    (void)value;
    return (int)bindings()->unsupported_register_status;
}

uint32_t ahv_display_service_gamma_body(void *self, const void *table)
{
    (void)self;
    (void)table;
    return bindings()->unsupported_register_status;
}

int ahv_display_service_validate_body(void *self, void *swap)
{
    const AhvDisplayServiceBindings *b = bindings();
    (void)self;
    void *surface = (void *)(uintptr_t)WORD(swap, 0x0c);
    int ok = !WORD(swap, 0x10) && !WORD(swap, 0x14) &&
             !WORD(swap, 0x88);
    if (surface != 0) {
        uint32_t surface_stride = WORD(surface, layout()->surface_stride);
        ok = ok && WORD(surface, layout()->surface_format) == 0x42475241 &&
             WORD(surface, layout()->surface_width) == b->width &&
             WORD(surface, layout()->surface_height) == b->height &&
             surface_stride >= b->width * 4u &&
             !WORD(swap, 0x18) && !WORD(swap, 0x1c) &&
             (!WORD(swap, 0x20) || WORD(swap, 0x20) == b->width) &&
             (!WORD(swap, 0x24) || WORD(swap, 0x24) == b->height) &&
             !WORD(swap, 0x48) && !WORD(swap, 0x4c) &&
             WORD(swap, 0x50) == b->width &&
             WORD(swap, 0x54) == b->height;
        void *descriptor = b->surface_descriptor(b->context, surface);
        uint32_t length = descriptor != 0 ?
            b->descriptor_length(b->context, descriptor) : 0;
        uint64_t needed = (uint64_t)surface_stride * (b->height - 1u) +
                          (uint64_t)b->width * 4u;
        ok = ok && descriptor != 0 && needed <= length;
    }
    if (!ok && rejected++ < 8) {
        DISPLAY_LOG("AppleHV display: reject layout surface=%p format=%x masks=%x/%x\n",
                    surface, surface != 0 ? WORD(surface, layout()->surface_format) : 0,
                    WORD(swap, 0x7c), WORD(swap, 0x80));
    }
    return ok;
}

void ahv_display_service_kick_body(void *self)
{
    const AhvDisplayServiceBindings *b = bindings();
    if (!timer_armed) {
        timer_armed = 1;
        arm_timer();
    }
    if (!WORD(self, layout()->power_active) || WORD(self, layout()->current_swap)) {
        return;
    }
    uintptr_t head = (uintptr_t)self + layout()->swap_queue;
    for (uint32_t limit = 0; limit < 128; ++limit) {
        void *swap = (void *)(uintptr_t)WORD(self, layout()->swap_queue);
        if ((uintptr_t)swap == head || WORD(swap, 0x7c) != WORD(swap, 0x80)) {
            return;
        }
        if (!ahv_display_service_validate_body(self, swap)) {
            fail("AppleHV display: queued invalid layout");
        }
#if defined(AHV_DISPLAY_PERF) && AHV_DISPLAY_PERF
        uint64_t perf_begin = perf_counter();
        uint64_t perf_source = 0, perf_expand = 0;
        uint32_t perf_hash = 2166136261u;
#endif
        void *surface = (void *)(uintptr_t)((WORD(swap, 0x7c) & 1u) ?
                            WORD(swap, 0x0c) : WORD(self, layout()->previous_surface));
        /* SpringBoard's null-surface opaque-black swap is the observed
         * lock/auto-dim boundary. Keep the last image visible while the
         * timer steps PWM down, then consume that swap and turn PH10 off.
         * A kick from another thread cannot accelerate the timer ramp. */
        if (b->panel_width && surface == 0 &&
            (WORD(swap, 0x7c) & 0x80000000u) != 0 &&
            WORD(swap, 0x84) == 0xff000000u && !backlight_blanked) {
            if (blank_fade_swap != swap) {
                blank_fade_swap = swap;
                blank_fade_start_tick = ticks;
                blank_fade_step = 0;
                DISPLAY_LOG("AppleHV display: backlight fade begin sequence=%u\n",
                            WORD(swap, 0x78));
                return;
            }
            uint32_t elapsed = ticks - blank_fade_start_tick;
            if (elapsed < BLANK_FADE_TICKS) {
                uint32_t step = (elapsed * BLANK_FADE_STEPS) /
                                BLANK_FADE_TICKS;
                if (step > blank_fade_step) {
                    uint32_t remaining = BLANK_FADE_STEPS - step;
                    uint32_t level = (backlight_level * remaining * remaining) /
                                     (BLANK_FADE_STEPS * BLANK_FADE_STEPS);
                    if (level == 0) {
                        level = 1;
                    }
                    if (b->set_backlight_level(b->context, level) != 0) {
                        fail("AppleHV display: backlight fade failed");
                    }
                    blank_fade_step = step;
                }
                return;
            }
            blank_fade_swap = 0;
        }
        if (surface != 0 &&
            (uintptr_t)surface != WORD(self, layout()->default_surface) &&
            !graphics_console_claimed) {
            /* Keep boot text on the initial/default surface presentation. */
            b->claim_graphics_console(b->context);
            graphics_console_claimed = 1;
            DISPLAY_LOG("AppleHV display: claimed graphics console\n");
        }
        if (surface != 0) {
            /* The 32-bit scanout path reads one packed pixel at a time. */
            uint32_t row[320];
            uint32_t width = b->width;
            uint32_t height = b->height;
            uint32_t row_bytes = width * 4u;
            uint32_t source_stride = WORD(surface, layout()->surface_stride);
            void *descriptor = b->surface_descriptor(b->context, surface);
            int panel_mode = b->panel_width != 0;
            AhvDisplaySurface panel = {
                (void *)scanout,
                panel_mode ? b->panel_width : width,
                panel_mode ? b->panel_height : height,
                panel_mode ? b->panel_stride_bytes : b->stride_bytes,
                b->scanout_length,
                AHV_DISPLAY_PIXEL_XRGB8888
            };
            /* The panel scans this buffer while we copy each row. Clearing
             * it on every swap exposes an all-black frame between updates. */
            if (panel_mode && !panel_cleared) {
                if (ahv_display_fill(&panel, 0) != AHV_DISPLAY_OK) {
                    fail("AppleHV display: panel clear rejected");
                }
                panel_cleared = 1;
            }
            for (uint32_t y = 0; y < height; ++y) {
#if defined(AHV_DISPLAY_PERF) && AHV_DISPLAY_PERF
                uint64_t perf_read_begin = perf_counter();
#endif
                uint32_t read = b->descriptor_read_bytes(
                    b->context, descriptor, y * source_stride, row, row_bytes);
#if defined(AHV_DISPLAY_PERF) && AHV_DISPLAY_PERF
                perf_source += perf_counter() - perf_read_begin;
#endif
                if (read != row_bytes) {
                    fail("AppleHV display: short descriptor read");
                }
#if defined(AHV_DISPLAY_PERF) && AHV_DISPLAY_PERF
                /* Sample 32 already copied pixels; no new source access.
                 * A changed fingerprint is evidence of sampled change only. */
                if ((y % 60u) == 0u) {
                    for (uint32_t x = 0; x < width; x += 80u)
                        perf_hash = (perf_hash ^ row[x]) * 16777619u;
                }
#endif
                AhvDisplaySurface src = {
                    row, width, 1, row_bytes, row_bytes,
                    AHV_DISPLAY_PIXEL_XRGB8888
                };
                uint32_t left = panel_mode ? (panel.width - width * 2u) / 2u : 0;
                uint32_t top = panel_mode ? (panel.height - height * 2u) / 2u : 0;
                AhvDisplaySurface dst_row = {
                    (void *)(scanout + (uintptr_t)y * b->stride_bytes),
                    width, 1, b->stride_bytes, b->stride_bytes,
                    AHV_DISPLAY_PIXEL_XRGB8888
                };
#if defined(AHV_DISPLAY_PERF) && AHV_DISPLAY_PERF
                perf_read_begin = perf_counter();
#endif
                AhvDisplayResult result = panel_mode ?
                    ahv_display_present_row_2x(&src, &panel,
                                               left, top + y * 2u) :
                    ahv_display_present(&src, &dst_row);
#if defined(AHV_DISPLAY_PERF) && AHV_DISPLAY_PERF
                perf_expand += perf_counter() - perf_read_begin;
#endif
                if (result != AHV_DISPLAY_OK) {
                    fail("AppleHV display: row copy rejected");
                }
            }
#if defined(AHV_DISPLAY_PERF) && AHV_DISPLAY_PERF
            ++perf_source_frames;
            if (perf_fingerprint_valid && perf_hash != perf_fingerprint)
                ++perf_changed_samples;
            perf_fingerprint = perf_hash;
            perf_fingerprint_valid = 1;
#endif
        } else if (surface == 0) {
            uint32_t color = (WORD(swap, 0x7c) & 0x80000000u) ?
                             WORD(swap, 0x84) : WORD(self, layout()->background_color);
            AhvDisplaySurface dst = {
                (void *)scanout,
                b->panel_width ? b->panel_width : b->width,
                b->panel_height ? b->panel_height : b->height,
                b->panel_stride_bytes ? b->panel_stride_bytes : b->stride_bytes,
                b->scanout_length, AHV_DISPLAY_PIXEL_XRGB8888
            };
            if (ahv_display_fill(&dst, color) != AHV_DISPLAY_OK) {
                fail("AppleHV display: background fill rejected");
            }
            if (b->panel_width) {
                panel_cleared = 0;
            }
            if (completed < 16) {
                DISPLAY_LOG("AppleHV display: background fill sequence=%u color=%x\n",
                            WORD(swap, 0x78), color);
            }
        }
#if defined(AHV_DISPLAY_PERF) && AHV_DISPLAY_PERF
        uint64_t perf_sync_begin = perf_counter();
#endif
        if (b->panel_width) {
            b->sync_scanout(b->context, scanout,
                            b->panel_stride_bytes * b->panel_height);
        }
        DISPLAY_MEMORY_BARRIER();
#if defined(AHV_DISPLAY_PERF) && AHV_DISPLAY_PERF
        uint64_t perf_sync_end = perf_counter();
        ahv_display_perf_sample(&perf_samples[PERF_SYNC], perf_sync_begin,
                                perf_sync_end, perf_sync_end - perf_sync_begin);
#endif
        /* LayerKit's screen-blank request ends in a null-surface, opaque
         * black swap. Let its last pixels reach scanout before switching off
         * the lamp. On wake, light the panel only after the first image copy. */
        if (b->panel_width) {
            uint32_t flags = WORD(swap, 0x7c);
            int blank = surface == 0 && (flags & 0x80000000u) != 0 &&
                        WORD(swap, 0x84) == 0xff000000u;
            if (blank && !backlight_blanked) {
                if (b->set_backlight_level(b->context, 0) != 0) {
                    fail("AppleHV display: backlight blank failed");
                }
                backlight_blanked = 1;
                DISPLAY_LOG("AppleHV display: backlight off at blank sequence=%u\n",
                            WORD(swap, 0x78));
            } else if (surface != 0 && backlight_blanked) {
                if (b->set_backlight_level(b->context, backlight_level) != 0) {
                    fail("AppleHV display: backlight wake failed");
                }
                backlight_blanked = 0;
                DISPLAY_LOG("AppleHV display: backlight wake level=%u sequence=%u\n",
                            backlight_level, WORD(swap, 0x78));
            }
        }
        /* CPU copy completion only; no physical VBlank is claimed. */
        uint32_t next = WORD(swap, 0);
        WORD(self, layout()->current_swap) = (uintptr_t)swap;
        WORD(self, layout()->swap_queue) = next;
        if (next == head) {
            WORD(self, layout()->swap_queue + 4u) = next;
        } else {
            WORD((void *)(uintptr_t)next, 4) = head;
        }
        if (completed++ < 8) {
            DISPLAY_LOG("AppleHV display: present sequence=%u surface=%p\n",
                        WORD(swap, 0x78), surface);
        }
#if defined(AHV_DISPLAY_PERF) && AHV_DISPLAY_PERF
        uint64_t perf_complete_begin = perf_counter();
#endif
        b->complete_swap(b->context, self);
#if defined(AHV_DISPLAY_PERF) && AHV_DISPLAY_PERF
        uint64_t perf_end = perf_counter();
        if (perf_previous_valid) {
            if (perf_begin >= perf_previous_end)
                ahv_display_perf_sample(&perf_samples[PERF_GAP], perf_previous_end,
                                         perf_begin, perf_begin - perf_previous_end);
            else
                ++perf_interleaved_gaps; /* A nested completion is not a gap. */
        }
        ahv_display_perf_sample(&perf_samples[PERF_COMPLETE], perf_complete_begin,
                                perf_end, perf_end - perf_complete_begin);
        ahv_display_perf_sample(&perf_samples[PERF_TOTAL], perf_begin,
                                perf_end, perf_end - perf_begin);
        if (surface != 0) {
            ahv_display_perf_sample(&perf_samples[PERF_SOURCE], perf_begin,
                                    perf_end, perf_source);
            ahv_display_perf_sample(&perf_samples[PERF_EXPAND], perf_begin,
                                    perf_end, perf_expand);
        }
        if (!perf_previous_valid || perf_end > perf_previous_end)
            perf_previous_end = perf_end;
        perf_previous_valid = 1;
        perf_report(0);
#endif
    }
    fail("AppleHV display: unexpected queue depth");
}

void ahv_display_service_power_body(void *self)
{
    WORD(self, layout()->power_active) = !!WORD(self, layout()->power_requested);
    WORD(self, layout()->power_scanout) = WORD(self, layout()->power_active) && WORD(self, layout()->power_visible);
    ahv_display_service_kick_body(self);
}

uint32_t ahv_display_service_set_properties_body(void *self, void *properties)
{
    const AhvDisplayServiceBindings *b = bindings();
    uint32_t level;
    int decoded = b->decode_brightness ?
        b->decode_brightness(b->context, properties, &level) : 1;
    if (decoded == 1) {
        return b->legacy_set_properties ?
            b->legacy_set_properties(b->context, self, properties) : 0xe00002c7u;
    }
    if (decoded != 0 || level > 1000u) return 0xe00002c2u;
    if (!b->panel_width || !b->set_backlight_level || !b->store_brightness)
        return 0xe00002c7u;
    /* A slider update during blank records the wake level without lighting
     * the panel. Failed hardware updates leave the reported value intact. */
    uint32_t hardware_level = visible_backlight_level(level);
    if (!backlight_blanked && b->set_backlight_level(b->context, hardware_level) != 0)
        return 0xe00002bcu;
    backlight_level = hardware_level;
    b->store_brightness(b->context, level);
    DISPLAY_LOG("AppleHV display: brightness requested=%u hardware=%u blanked=%u\n",
                level, hardware_level, backlight_blanked);
    return 0;
}

void ahv_display_service_tick_body(void *self, void *source)
{
    const AhvDisplayServiceBindings *b = bindings();
    if (!timer_armed || source != frame_timer) {
        return;
    }
    if (WORD(self, layout()->power_active)) {
        b->software_frame_tick(b->context, self,
                               b->frame_elapsed_nanoseconds);
        ahv_display_service_kick_body(self);
        if (WORD(self, layout()->frame_listeners) != (uintptr_t)self + layout()->frame_listeners) {
            b->software_frame_notify(
                b->context, self, WORD(self, layout()->frame_times + 0u), WORD(self, layout()->frame_times + 4u),
                WORD(self, layout()->frame_times + 8u), WORD(self, layout()->frame_times + 12u), WORD(self, layout()->frame_times + 16u),
                WORD(self, layout()->frame_times + 20u));
            if (notifications++ < 4) {
                DISPLAY_LOG("AppleHV display: software frame notification=%u\n",
                            notifications);
            }
        }
    }
    if (ticks++ < 2) {
        DISPLAY_LOG("AppleHV display: software frame timer tick=%u\n", ticks);
    }
    arm_timer();
}
