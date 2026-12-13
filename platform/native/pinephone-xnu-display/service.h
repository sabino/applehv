/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_XNU_DISPLAY_SERVICE_H
#define APPLEHV_PINEPHONE_XNU_DISPLAY_SERVICE_H

#include <stdint.h>

typedef void (*AhvDisplayTimerCallback)(void *target, void *source);

/* Reviewed object fields that changed between CoreSurface and IOSurface.
 * Common swap fields retain their original ABI. Offsets are bytes. */
typedef struct {
    uint16_t power_requested;
    uint16_t power_visible;
    uint16_t power_active;
    uint16_t power_scanout;
    uint16_t default_surface;
    uint16_t current_swap;
    uint16_t swap_queue;
    uint16_t previous_surface;
    uint16_t background_color;
    uint16_t frame_listeners;
    uint16_t frame_times;
    uint16_t surface_allocated;
    uint16_t surface_width;
    uint16_t surface_height;
    uint16_t surface_stride;
    uint16_t surface_format;
    uint16_t surface_length;
    uint16_t surface_descriptor;
    /* Zero when the default swap does not have a source rectangle. */
    uint16_t setup_source_rect;
    const char *global_surface_property;
} AhvDisplayServiceLayout;

/*
 * Firmware-specific operations and values are injected by the private caller.
 * The reusable implementation contains no kernel addresses or MMIO access.
 * These callbacks describe the original IOMobileFramebuffer boundary; they
 * do not claim a physical panel, hardware VBlank, or complete framebuffer
 * provider.
 */
typedef struct {
    void *context;

    int (*log)(const char *format, ...);
    void (*panic)(const char *message);

    uintptr_t (*map_physical)(void *context, uintptr_t physical_address,
                              uint32_t length);

    void *(*timer_create)(void *context, void *target,
                          AhvDisplayTimerCallback callback);
    void *(*get_work_loop)(void *context, void *owner);
    int (*work_loop_add_event_source)(void *context, void *work_loop,
                                      void *event_source);
    int (*work_loop_remove_event_source)(void *context, void *work_loop,
                                         void *event_source);
    void (*event_source_enable)(void *context, void *event_source);
    void (*timer_cancel)(void *context, void *timer);
    int (*timer_arm)(void *context, void *timer, uint32_t delay_us);
    void (*release_object)(void *context, void *object);

    void *(*dictionary_create)(void *context, uint32_t capacity,
                               uint32_t options);
    int (*dictionary_set)(void *context, void *dictionary, const char *key,
                          const void *value);
    void *(*create_global_surface)(void *context, void *surface_root,
                                   void *properties);
    void *(*create_physical_descriptor)(void *context,
                                        uintptr_t physical_address,
                                        uint32_t length,
                                        uint32_t direction);
    void *(*surface_descriptor)(void *context, void *surface);
    uint32_t (*descriptor_length)(void *context, void *descriptor);
    uint32_t (*descriptor_read_bytes)(void *context, void *descriptor,
                                      uint32_t offset, void *buffer,
                                      uint32_t length);

    void (*complete_swap)(void *context, void *display);
    void (*software_frame_tick)(void *context, void *display,
                                uint32_t elapsed_nanoseconds);
    void (*software_frame_notify)(void *context, void *display,
                                  uint32_t arg0, uint32_t arg1,
                                  uint32_t arg2, uint32_t arg3,
                                  uint32_t arg4, uint32_t arg5);

    /* Transfer display ownership away from boot-console text output. */
    void (*claim_graphics_console)(void *context);
    /* Restore the saved console dispatch routing when a claimed provider stops. */
    void (*restore_text_console)(void *context);

    /* OSBoolean true object used by the selected global-surface property. */
    const void *const *global_surface_true_slot;

    uintptr_t scanout_physical_address;
    /* Writable default surface backing, separate from the scanout RAM. */
    uintptr_t default_surface_physical_address;
    uint32_t scanout_length;
    uint32_t width;
    uint32_t height;
    uint32_t stride_bytes;
    uint32_t physical_descriptor_direction;
    uint32_t timer_delay_microseconds;
    uint32_t frame_elapsed_nanoseconds;
    uint32_t unsupported_register_status;

    /* Optional physical-panel presentation. Zero keeps the 320x480 RAM mode. */
    uint32_t panel_width;
    uint32_t panel_height;
    uint32_t panel_stride_bytes;
    uint32_t default_surface_length;
    /* Required in panel mode to make CPU writes visible to display DMA. */
    void (*sync_scanout)(void *context, uintptr_t mapping, uint32_t length);
    /* Panel backlight level in permille; zero must also deassert enable. */
    int (*set_backlight_level)(void *context, uint32_t permille);
    /* Optional original HID display discovery/property bridge. */
    int (*publish_backlight)(void *context, void *self, uint32_t permille);
    /* 0 = valid brightness, 1 = other properties, -1 = malformed request. */
    int (*decode_brightness)(void *context, void *properties, uint32_t *level);
    void (*store_brightness)(void *context, uint32_t level);
    void (*release_backlight)(void *context);
    uint32_t (*legacy_set_properties)(void *context, void *self, void *properties);
    /* Visible slider minimum in hardware permille. Explicit blank still uses 0. */
    uint32_t minimum_visible_backlight_level;
    /* NULL preserves the established 4A102 ABI for existing callers. */
    const AhvDisplayServiceLayout *layout;
} AhvDisplayServiceBindings;

/* Supplied by the integrating kernel-specific unit. */
extern const AhvDisplayServiceBindings ahv_display_service_bindings;

/* Both page-backed ranges must fit physical 32-bit space and be disjoint. */
int ahv_display_service_memory_ranges_valid(uintptr_t scanout_address,
                                            uintptr_t default_address,
                                            uint32_t length);
int ahv_display_service_memory_ranges_valid_lengths(
    uintptr_t scanout_address, uint32_t scanout_length,
    uintptr_t default_address, uint32_t default_length);

/* Legacy Thumb entries: callback arguments arrive in the standard r0-r3 ABI. */
int native_display_start(void *self, void *provider);
void native_display_stop(void *self, void *provider);
void native_display_setup(void *self);
void native_display_kick(void *self);
int native_display_validate(void *self, void *swap);
void native_display_power(void *self);
uint32_t native_display_default(void *self);
int native_display_register_write(void *self, uint32_t reg, uint32_t value);
int native_display_register_read(void *self, uint32_t reg, uint32_t *value);
uint32_t native_display_gamma(void *self, const void *table);
void native_display_tick(void *target, void *source);
uint32_t native_display_set_properties(void *self, void *properties);

#endif
