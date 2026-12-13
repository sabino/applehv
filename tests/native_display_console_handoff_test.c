/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../platform/native/pinephone-xnu-display/service.h"

#define WORD(object, offset) (*(uint32_t *)((uint8_t *)(object) + (offset)))
#ifdef AHV_DISPLAY_LAYOUT_TEST
#include "test_display_layout.h"
#define SURFACE_BYTES 0x90u
#define SURFACE_DESCRIPTOR test_display_layout.surface_descriptor
#define SURFACE_WIDTH test_display_layout.surface_width
#define SURFACE_HEIGHT test_display_layout.surface_height
#define SURFACE_STRIDE test_display_layout.surface_stride
#define SURFACE_FORMAT test_display_layout.surface_format
#define DEFAULT_SURFACE test_display_layout.default_surface
#define CURRENT_SWAP test_display_layout.current_swap
#define SWAP_QUEUE test_display_layout.swap_queue
#else
#define SURFACE_BYTES 0x54u
#define SURFACE_DESCRIPTOR 0x20u
#define SURFACE_WIDTH 0x38u
#define SURFACE_HEIGHT 0x3cu
#define SURFACE_STRIDE 0x40u
#define SURFACE_FORMAT 0x48u
#define DEFAULT_SURFACE 0x180u
#define CURRENT_SWAP 0x160u
#define SWAP_QUEUE 0x164u
#endif
#ifdef AHV_PANEL_TEST
#define SCANOUT_ADDRESS 0x47c00000u
#define DEFAULT_ADDRESS 0x57f00000u
#define SCANOUT_BYTES 0x3f5000u
#else
#define SCANOUT_ADDRESS 0x1000u
#define DEFAULT_ADDRESS 0xa0000u
#define SCANOUT_BYTES (320u * 480u * 4u)
#endif

typedef struct {
    uint8_t *bytes;
    uint32_t length;
} MockDescriptor;

static uint8_t scanout[SCANOUT_BYTES];
static uint8_t default_pixels[320u * 480u * 4u];
static uint8_t candidate_pixels[320u * 480u * 4u];
static uint8_t default_surface[SURFACE_BYTES];
static MockDescriptor default_descriptor = {
    default_pixels, sizeof(default_pixels)
};
static MockDescriptor candidate_descriptor = {
    candidate_pixels, sizeof(candidate_pixels)
};
static uint32_t claim_count;
static uint32_t restore_count;
static uint32_t copy_count;
static uint32_t completion_count;
static uint32_t event_sequence;
static uint32_t claim_sequence;
static uint32_t first_nondefault_copy_sequence;
static uint32_t timer_object;
static uint32_t loop_object;
static uint32_t default_boolean;
static uint32_t context_object;
static const void *global_true = &default_boolean;
static uint32_t default_descriptor_count;
static uint32_t scanout_sync_count;
#ifdef AHV_PANEL_TEST
static uint32_t backlight_levels[96];
static uint32_t published_level, stored_level, backlight_failure;
static uint32_t backlight_count;
#endif

static int mock_log(const char *format, ...)
{
    (void)format;
    return 0;
}

static void mock_panic(const char *message)
{
    fprintf(stderr, "unexpected display panic: %s\n", message);
    abort();
}

static uintptr_t mock_map_physical(void *context, uintptr_t address,
                                   uint32_t length)
{
    (void)context;
    assert(address == SCANOUT_ADDRESS);
    assert(length == sizeof(scanout));
    return (uintptr_t)scanout;
}

static void *mock_timer_create(void *context, void *target,
                               AhvDisplayTimerCallback callback)
{
    (void)context;
    assert(target != NULL);
    assert(callback != NULL);
    return &timer_object;
}

static void *mock_get_work_loop(void *context, void *owner)
{
    (void)context;
    assert(owner != NULL);
    return &loop_object;
}

static int mock_add_event(void *context, void *loop, void *event)
{
    (void)context;
    assert(loop == &loop_object);
    assert(event == &timer_object);
    return 0;
}

static int mock_remove_event(void *context, void *loop, void *event)
{
    return mock_add_event(context, loop, event);
}

static void mock_enable_event(void *context, void *event)
{
    (void)context;
    assert(event == &timer_object);
}

static void mock_timer_cancel(void *context, void *timer)
{
    (void)context;
    assert(timer == &timer_object);
}

static int mock_timer_arm(void *context, void *timer, uint32_t delay)
{
    (void)context;
    assert(timer == &timer_object);
    assert(delay == 1000u);
    return 0;
}

static void mock_release(void *context, void *object)
{
    (void)context;
    assert(object == &timer_object || object == &context_object);
}

static void *mock_dictionary(void *context, uint32_t capacity,
                             uint32_t options)
{
    (void)context;
    (void)capacity;
    (void)options;
    return &context_object;
}

static int mock_dictionary_set(void *context, void *dictionary,
                               const char *key, const void *value)
{
    (void)context;
    (void)dictionary;
#ifdef AHV_DISPLAY_LAYOUT_TEST
    assert(strcmp(key, test_display_layout.global_surface_property) == 0);
#else
    assert(strcmp(key, "IOCSBufferGlobal") == 0);
#endif
    assert(value == global_true);
    return 1;
}

static void *mock_global_surface(void *context, void *root, void *properties)
{
    (void)context;
    assert(root == &context_object);
    assert(properties == &context_object);
    return default_surface;
}

static void *mock_physical_descriptor(void *context, uintptr_t address,
                                      uint32_t length, uint32_t direction)
{
    (void)context;
    assert(address == DEFAULT_ADDRESS);
    assert(length == sizeof(default_pixels));
    assert(direction == 3u);
    default_descriptor_count++;
    return &default_descriptor;
}

static void *mock_surface_descriptor(void *context, void *surface)
{
    (void)context;
    return (void *)(uintptr_t)WORD(surface, SURFACE_DESCRIPTOR);
}

static uint32_t mock_descriptor_length(void *context, void *descriptor)
{
    (void)context;
    return ((MockDescriptor *)descriptor)->length;
}

static uint32_t mock_descriptor_read(void *context, void *descriptor,
                                     uint32_t offset, void *buffer,
                                     uint32_t length)
{
    (void)context;
    MockDescriptor *mock = (MockDescriptor *)descriptor;
    if (mock == &candidate_descriptor) {
        assert(claim_count == 1u);
#ifdef AHV_PANEL_TEST
        if (copy_count == 480u && offset == 0u) {
            /* The old image must still be visible when the next copy begins.
             * A full-panel clear here would expose black during the copy. */
            const uint32_t *panel = (const uint32_t *)scanout;
            const uint32_t *previous = (const uint32_t *)default_pixels;
            assert(panel[240u * 720u + 40u] == previous[0]);
        }
#endif
        if (first_nondefault_copy_sequence == 0u) {
            first_nondefault_copy_sequence = ++event_sequence;
        }
    }
    assert((uint64_t)offset + length <= mock->length);
    memcpy(buffer, mock->bytes + offset, length);
    copy_count++;
    return length;
}

static void mock_complete_swap(void *context, void *display)
{
    (void)context;
    WORD(display, CURRENT_SWAP) = 0;
    completion_count++;
}

static void mock_frame_tick(void *context, void *display, uint32_t elapsed)
{
    (void)context;
    (void)display;
    (void)elapsed;
}

static void mock_frame_notify(void *context, void *display, uint32_t a,
                              uint32_t b, uint32_t c, uint32_t d, uint32_t e,
                              uint32_t f)
{
    (void)context;
    (void)display;
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    (void)e;
    (void)f;
}

static void mock_claim_graphics(void *context)
{
    (void)context;
    claim_count++;
    claim_sequence = ++event_sequence;
}

static void mock_restore_text(void *context)
{
    (void)context;
    restore_count++;
}

#ifdef AHV_PANEL_TEST
static int mock_backlight(void *context, uint32_t permille)
{
    (void)context;
    assert(permille <= 1000u);
    if(backlight_failure) return -1;
    assert(backlight_count < sizeof(backlight_levels) /
                              sizeof(backlight_levels[0]));
    backlight_levels[backlight_count++] = permille;
    if (permille != 0) {
        assert(scanout_sync_count >= 4u || backlight_count == 2u);
    }
    return 0;
}

static int mock_publish(void *context,void *self,uint32_t level) {
    (void)context;(void)self;published_level=level;stored_level=level;return 0;
}
static int mock_decode(void *context,void *properties,uint32_t *level) {
    (void)context;
    if (!properties) return 1;
    if (*(int32_t *)properties < 0) return -1;
    *level=*(uint32_t *)properties;
    return 0;
}
static void mock_store(void *context,uint32_t level) {
    (void)context;stored_level=level;
}
static uint32_t mock_legacy(void *context,void *self,void *properties) {
    (void)context;(void)self;(void)properties;return 0x12345678u;
}

static void mock_sync_scanout(void *context, uintptr_t mapping,
                              uint32_t length)
{
    (void)context;
    assert(mapping == (uintptr_t)scanout);
    assert(length == 720u * 1440u * 4u);
    scanout_sync_count++;
}
#endif

const AhvDisplayServiceBindings ahv_display_service_bindings = {
#ifdef AHV_DISPLAY_LAYOUT_TEST
    .layout = &test_display_layout,
#endif
    .context = &context_object,
    .log = mock_log,
    .panic = mock_panic,
    .map_physical = mock_map_physical,
    .timer_create = mock_timer_create,
    .get_work_loop = mock_get_work_loop,
    .work_loop_add_event_source = mock_add_event,
    .work_loop_remove_event_source = mock_remove_event,
    .event_source_enable = mock_enable_event,
    .timer_cancel = mock_timer_cancel,
    .timer_arm = mock_timer_arm,
    .release_object = mock_release,
    .dictionary_create = mock_dictionary,
    .dictionary_set = mock_dictionary_set,
    .create_global_surface = mock_global_surface,
    .create_physical_descriptor = mock_physical_descriptor,
    .surface_descriptor = mock_surface_descriptor,
    .descriptor_length = mock_descriptor_length,
    .descriptor_read_bytes = mock_descriptor_read,
    .complete_swap = mock_complete_swap,
    .software_frame_tick = mock_frame_tick,
    .software_frame_notify = mock_frame_notify,
    .claim_graphics_console = mock_claim_graphics,
    .restore_text_console = mock_restore_text,
    .global_surface_true_slot = &global_true,
    .scanout_physical_address = SCANOUT_ADDRESS,
    .default_surface_physical_address = DEFAULT_ADDRESS,
    .scanout_length = sizeof(scanout),
    .width = 320u,
    .height = 480u,
    .stride_bytes = 1280u,
    .physical_descriptor_direction = 3u,
    .timer_delay_microseconds = 1000u,
    .frame_elapsed_nanoseconds = 16666667u,
    .unsupported_register_status = 0xe00002c7u,
#ifdef AHV_PANEL_TEST
    .panel_width = 720u,
    .panel_height = 1440u,
    .panel_stride_bytes = 2880u,
    .default_surface_length = sizeof(default_pixels),
    .sync_scanout = mock_sync_scanout,
    .set_backlight_level = mock_backlight,
    .minimum_visible_backlight_level = 189u,
    .publish_backlight = mock_publish,
    .decode_brightness = mock_decode,
    .store_brightness = mock_store,
    .legacy_set_properties = mock_legacy,
#endif
};

/* The start body stores this Thumb entry pointer in the fake timer. */
void native_display_tick(void *target, void *source)
{
    (void)target;
    (void)source;
}

extern int ahv_display_service_start_body(void *self, void *provider);
extern void ahv_display_service_stop_body(void *self, void *provider);
extern void ahv_display_service_setup_body(void *self);
extern void ahv_display_service_kick_body(void *self);
extern void ahv_display_service_tick_body(void *self, void *source);
extern uint32_t ahv_display_service_set_properties_body(void *self,void *properties);

static uint32_t checksum(const uint8_t *bytes, uint32_t length)
{
    uint32_t hash = 2166136261u;
    for (uint32_t i = 0; i < length; ++i) {
        hash = (hash ^ bytes[i]) * 16777619u;
    }
    return hash;
}

static void assert_scanout_matches(const uint8_t *source)
{
#ifdef AHV_PANEL_TEST
    const uint32_t *source_pixels = (const uint32_t *)source;
    const uint32_t *panel_pixels = (const uint32_t *)scanout;
    const uint32_t locations[][2] = {{0, 0}, {1, 1}, {159, 239}, {319, 479}};
    for (uint32_t i = 0; i < 4u; ++i) {
        uint32_t sx = locations[i][0];
        uint32_t sy = locations[i][1];
        uint32_t expected = source_pixels[sy * 320u + sx];
        uint32_t px = 40u + sx * 2u;
        uint32_t py = 240u + sy * 2u;
        assert(panel_pixels[py * 720u + px] == expected);
        assert(panel_pixels[py * 720u + px + 1u] == expected);
        assert(panel_pixels[(py + 1u) * 720u + px] == expected);
        assert(panel_pixels[(py + 1u) * 720u + px + 1u] == expected);
    }
    assert(panel_pixels[0] == 0u);
    assert(panel_pixels[240u * 720u + 39u] == 0u);
    assert(panel_pixels[1200u * 720u] == 0u);
    assert(scanout[720u * 1440u * 4u] == 0x5au);
#else
    assert(memcmp(scanout, source, sizeof(scanout)) == 0);
#endif
}

static void init_surface(uint8_t *surface, MockDescriptor *descriptor)
{
    memset(surface, 0, SURFACE_BYTES);
    WORD(surface, SURFACE_DESCRIPTOR) = (uintptr_t)descriptor;
    WORD(surface, SURFACE_WIDTH) = 320u;
    WORD(surface, SURFACE_HEIGHT) = 480u;
    WORD(surface, SURFACE_STRIDE) = 1280u;
    WORD(surface, SURFACE_FORMAT) = 0x42475241u;
}

static void init_swap(uint8_t *swap, void *head, void *surface)
{
    memset(swap, 0, 0x90u);
    WORD(swap, 0x00) = (uintptr_t)head;
    WORD(swap, 0x0c) = (uintptr_t)surface;
    WORD(swap, 0x50) = 320u;
    WORD(swap, 0x54) = 480u;
    WORD(swap, 0x7c) = 1u;
    WORD(swap, 0x80) = 1u;
}

int main(void)
{
    static uint32_t display_words[0x200u / sizeof(uint32_t)] = {0};
    static uint8_t candidate_surface[SURFACE_BYTES] = {0};
    static uint8_t default_swap[0x90u];
    static uint8_t candidate_swap[0x90u];
    static uint8_t candidate_swap_again[0x90u];
    static uint8_t default_swap_again[0x90u];
#ifdef AHV_PANEL_TEST
    static uint8_t blank_swap[0x90u];
    static uint8_t wake_swap[0x90u];
#endif

#ifndef AHV_PANEL_TEST
    assert(ahv_display_service_memory_ranges_valid(0x1000u, 0xa0000u,
                                                    sizeof(scanout)));
    assert(ahv_display_service_memory_ranges_valid(0x1000u, 0x97000u,
                                                    sizeof(scanout)));
    assert(ahv_display_service_memory_ranges_valid(0xfff6a000u, 0x1000u,
                                                    sizeof(scanout)));
    assert(!ahv_display_service_memory_ranges_valid(0, 0xa0000u,
                                                     sizeof(scanout)));
    assert(!ahv_display_service_memory_ranges_valid(0x1000u, 0,
                                                     sizeof(scanout)));
    assert(!ahv_display_service_memory_ranges_valid(0x1001u, 0xa0000u,
                                                     sizeof(scanout)));
    assert(!ahv_display_service_memory_ranges_valid(0x1000u, 0xa0001u,
                                                     sizeof(scanout)));
    assert(!ahv_display_service_memory_ranges_valid(0x1000u, 0xa0000u,
                                                     0));
    assert(!ahv_display_service_memory_ranges_valid(0x1000u, 0xa0000u,
                                                     0x1001u));
    assert(!ahv_display_service_memory_ranges_valid(0x1000u, 0x97000u,
                                                     sizeof(scanout) + 0x1000u));
    assert(!ahv_display_service_memory_ranges_valid(0xfffff000u, 0x1000u,
                                                     sizeof(scanout)));
#if UINTPTR_MAX > UINT32_MAX
    assert(!ahv_display_service_memory_ranges_valid(
        UINTPTR_MAX & ~(uintptr_t)0xfffu, 0x1000u, 0x1000u));
#endif
#endif
    assert(ahv_display_service_memory_ranges_valid_lengths(
        0x47c00000u, 0x3f5000u, 0x57f00000u, 0x96000u));
    assert(!ahv_display_service_memory_ranges_valid_lengths(
        0x47c00000u, 0x3f5000u, 0x47ff0000u, 0x96000u));
    assert(!ahv_display_service_memory_ranges_valid_lengths(
        0x47c00000u, 0x3f4800u, 0x57f00000u, 0x96000u));

    memset(scanout, 0x5a, sizeof(scanout));
    for (uint32_t i = 0; i < sizeof(default_pixels); ++i) {
        default_pixels[i] = (uint8_t)(i * 7u + 0x31u);
    }
    for (uint32_t i = 0; i < sizeof(candidate_pixels); ++i) {
        candidate_pixels[i] = (uint8_t)(i * 17u + 3u);
    }
    uint32_t default_hash = checksum(default_pixels, sizeof(default_pixels));
    init_surface(candidate_surface, &candidate_descriptor);
    void *display = (void *)display_words;
    /* The service ABI stores AArch32 pointers even in the native-host fallback. */
    assert((uintptr_t)display <= UINT32_MAX);
    assert((uintptr_t)candidate_surface <= UINT32_MAX);
    assert((uintptr_t)default_surface <= UINT32_MAX);
    assert((uintptr_t)&candidate_descriptor <= UINT32_MAX);
    assert((uintptr_t)&context_object <= UINT32_MAX);
    WORD(display, 0x54) = (uintptr_t)&context_object;
    WORD(default_surface, 8) = 0x12345678u;

    /* Stopping before graphics ownership has been claimed is a no-op. */
    ahv_display_service_stop_body(display, NULL);
    assert(restore_count == 0u);

    assert(ahv_display_service_start_body(display, NULL) == 1);
#ifdef AHV_PANEL_TEST
    assert(backlight_count == 2u && backlight_levels[0] == 0u &&
           backlight_levels[1] == 595u);
#endif
    ahv_display_service_setup_body(display);
    assert(default_descriptor_count == 1u);
    assert(WORD(display, DEFAULT_SURFACE) == (uintptr_t)default_surface);
    assert(WORD(default_surface, SURFACE_DESCRIPTOR) == (uintptr_t)&default_descriptor);
#ifdef AHV_DISPLAY_LAYOUT_TEST
    if (test_display_layout.setup_source_rect) {
        uint32_t offset = test_display_layout.setup_source_rect;
        assert(WORD(display, offset) == 0u);
        assert(WORD(display, offset + 4u) == 0u);
        assert(WORD(display, offset + 8u) == 320u);
        assert(WORD(display, offset + 12u) == 480u);
    }
#endif

    /* The default source paints A without claiming graphics ownership. */
    void *head = (uint8_t *)display + SWAP_QUEUE;
    init_swap(default_swap, head, default_surface);
    WORD(display, SWAP_QUEUE) = (uintptr_t)default_swap;
    ahv_display_service_kick_body(display);
    assert(claim_count == 0u);
    assert(copy_count == 480u);
    assert(completion_count == 1u);
    assert_scanout_matches(default_pixels);
    assert(checksum(default_pixels, sizeof(default_pixels)) == default_hash);

    /* A validated nondefault surface claims once before descriptor copying. */
    init_swap(candidate_swap, head, candidate_surface);
    WORD(display, SWAP_QUEUE) = (uintptr_t)candidate_swap;
    ahv_display_service_kick_body(display);
    assert(claim_count == 1u);
    assert(claim_sequence < first_nondefault_copy_sequence);
    assert(copy_count == 960u);
    assert(completion_count == 2u);
    assert_scanout_matches(candidate_pixels);
    assert(checksum(default_pixels, sizeof(default_pixels)) == default_hash);

    /* A second nondefault surface must not switch away from the saved index again. */
    init_swap(candidate_swap_again, head, candidate_surface);
    WORD(display, SWAP_QUEUE) = (uintptr_t)candidate_swap_again;
    ahv_display_service_kick_body(display);
    assert(claim_count == 1u);
    assert(copy_count == 1440u);
    assert(completion_count == 3u);
    assert(restore_count == 0u);

    /* Returning to A must read the intact default backing after B painted. */
    init_swap(default_swap_again, head, default_surface);
    WORD(display, SWAP_QUEUE) = (uintptr_t)default_swap_again;
    ahv_display_service_kick_body(display);
    assert(claim_count == 1u);
    assert(copy_count == 1920u);
    assert(completion_count == 4u);
    assert_scanout_matches(default_pixels);
    assert(checksum(default_pixels, sizeof(default_pixels)) == default_hash);
#ifdef AHV_PANEL_TEST
    assert(scanout_sync_count == 4u);
    init_swap(blank_swap, head, NULL);
    WORD(blank_swap, 0x7c) = 0x80000007u;
    WORD(blank_swap, 0x80) = 0x80000007u;
    WORD(blank_swap, 0x84) = 0xff000000u;
    WORD(display, SWAP_QUEUE) = (uintptr_t)blank_swap;
    ahv_display_service_kick_body(display);
    assert(completion_count == 4u);
    assert(scanout_sync_count == 4u);
    uint32_t fade_start = backlight_count;
    for (uint32_t i = 0; i < 60u; ++i) {
        ahv_display_service_tick_body(display, &timer_object);
        assert(completion_count == 4u);
        assert(scanout_sync_count == 4u);
        assert_scanout_matches(default_pixels);
    }
    assert(backlight_count - fade_start >= 40u);
    assert(backlight_count - fade_start <= 50u);
    for (uint32_t i = fade_start; i < backlight_count; ++i) {
        assert(backlight_levels[i] > 0u);
        assert(backlight_levels[i] <= backlight_levels[i - 1u]);
    }
    ahv_display_service_tick_body(display, &timer_object);
    assert(completion_count == 5u);
    assert(backlight_levels[backlight_count - 1u] == 0u);
    assert(scanout_sync_count == 5u);

    /* Changing brightness while blank preserves darkness and changes wake. */
    assert(published_level == 500u);
    uint32_t request=120u, before_count=backlight_count;
    assert(ahv_display_service_set_properties_body(display,&request)==0);
    assert(stored_level==120u && backlight_count==before_count);
    request=1001u;
    assert(ahv_display_service_set_properties_body(display,&request)==0xe00002c2u);
    request=0xffffffffu;
    assert(ahv_display_service_set_properties_body(display,&request)==0xe00002c2u);
    assert(stored_level==120u && backlight_count==before_count);
    assert(ahv_display_service_set_properties_body(display,NULL)==0x12345678u);

    init_swap(wake_swap, head, candidate_surface);
    WORD(display, SWAP_QUEUE) = (uintptr_t)wake_swap;
    ahv_display_service_kick_body(display);
    assert(backlight_levels[backlight_count - 1u] == 286u);
    request=1000u;
    assert(ahv_display_service_set_properties_body(display,&request)==0);
    assert(backlight_levels[backlight_count-1u]==1000u && stored_level==1000u);
    backlight_failure=1u;request=25u;
    assert(ahv_display_service_set_properties_body(display,&request)==0xe00002bcu);
    assert(stored_level==1000u);
    backlight_failure=0u;request=0u;
    assert(ahv_display_service_set_properties_body(display,&request)==0);
    assert(backlight_levels[backlight_count-1u]==189u && stored_level==0u);
    assert_scanout_matches(candidate_pixels);
    assert(scanout_sync_count == 6u);
#else
    assert(scanout_sync_count == 0u);
#endif

    ahv_display_service_stop_body(display, NULL);
    assert(restore_count == 1u);
#ifdef AHV_PANEL_TEST
    assert(backlight_levels[backlight_count - 1u] == 0u);
#endif
    ahv_display_service_stop_body(display, NULL);
    assert(restore_count == 1u);

    puts("native_display_console_handoff_test: PASS");
    return 0;
}
