/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_NATIVE_INPUT_SERVICE_H
#define APPLEHV_NATIVE_INPUT_SERVICE_H

#include <stdint.h>

typedef void (*AhvInputTimerCallback)(void *target, void *source);

/* Experimental QEMU input bridge. Firmware-specific calls are supplied by
 * the private integration; this source contains no Apple code or addresses.
 */
typedef struct {
    void *context;
    int (*original_start)(void *self, void *provider);
    volatile const uint32_t *(*map_bridge)(void *context,
                                           uintptr_t physical_address,
                                           uint32_t length);
    void *(*timer_create)(void *context, void *target,
                          AhvInputTimerCallback callback);
    void *(*get_work_loop)(void *context, void *owner);
    int (*work_loop_add_event_source)(void *context, void *loop, void *source);
    int (*work_loop_remove_event_source)(void *context, void *loop, void *source);
    void (*event_source_enable)(void *context, void *source);
    int (*timer_arm)(void *context, void *timer, uint32_t delay_us);
    void (*timer_cancel)(void *context, void *timer);
    void (*release_object)(void *context, void *object);
    int (*timestamp)(void *context, uint32_t *high, uint32_t *low);
    int (*dispatch_keyboard_event)(void *context, void *service,
                                   uint32_t high, uint32_t low,
                                   uint32_t usage_page, uint32_t usage,
                                   uint32_t pressed, uint32_t options);
    void (*log)(void *context, const char *message, uint32_t value);
    uintptr_t bridge_physical_address;
    uint32_t poll_interval_us;
} AhvInputServiceBindings;

extern const AhvInputServiceBindings ahv_input_service_bindings;

int native_input_start(void *self, void *provider);
void native_input_tick(void *target, void *source);
void native_input_shutdown(void);

#endif
