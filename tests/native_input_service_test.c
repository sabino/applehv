#include "service.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    unsigned calls;
    uint32_t usage[8];
    uint32_t pressed[8];
    unsigned cancelled;
    unsigned removed;
    unsigned released;
    uint32_t bridge[2];
} FakeInput;

static FakeInput fake;
static int service_object;
static int timer_object;

static int original_start(void *self, void *provider)
{
    return self == &service_object && provider == &fake;
}

static volatile const uint32_t *map_bridge(void *context, uintptr_t address,
                                            uint32_t length)
{
    assert(context == &fake && address == 0x0b000000u && length == 0x1000u);
    return fake.bridge;
}

static void *timer_create(void *context, void *target,
                          AhvInputTimerCallback callback)
{
    assert(context == &fake && target == &service_object && callback);
    return &timer_object;
}

static void *get_work_loop(void *context, void *owner)
{
    assert(context == &fake && owner == &service_object);
    return &fake;
}

static int add_event_source(void *context, void *loop, void *source)
{
    assert(context == &fake && loop == &fake && source == &timer_object);
    return 0;
}

static int remove_event_source(void *context, void *loop, void *source)
{
    assert(context == &fake && loop == &fake && source == &timer_object);
    fake.removed++;
    return 0;
}

static void event_source_enable(void *context, void *source)
{
    assert(context == &fake && source == &timer_object);
}

static int timer_arm(void *context, void *timer, uint32_t delay_us)
{
    assert(context == &fake && timer == &timer_object && delay_us == 10000u);
    return 0;
}

static void timer_cancel(void *context, void *timer)
{
    assert(context == &fake && timer == &timer_object);
    fake.cancelled++;
}

static void release_object(void *context, void *object)
{
    assert(context == &fake && object == &timer_object);
    fake.released++;
}

static int timestamp(void *context, uint32_t *high, uint32_t *low)
{
    assert(context == &fake);
    *high = 1;
    *low = fake.calls + 2;
    return 1;
}

static int dispatch_keyboard_event(void *context, void *service,
                                   uint32_t high, uint32_t low,
                                   uint32_t usage_page, uint32_t usage,
                                   uint32_t pressed, uint32_t options)
{
    assert(context == &fake && service == &service_object);
    assert(high == 1 && low == fake.calls + 2);
    assert(usage_page == 0x0c && options == 0 && pressed <= 1);
    assert(fake.calls < 8);
    fake.usage[fake.calls] = usage;
    fake.pressed[fake.calls] = pressed;
    fake.calls++;
    return 1;
}

static void log_message(void *context, const char *message, uint32_t value)
{
    assert(context == &fake && message);
    (void)value;
}

const AhvInputServiceBindings ahv_input_service_bindings = {
    .context = &fake,
    .original_start = original_start,
    .map_bridge = map_bridge,
    .timer_create = timer_create,
    .get_work_loop = get_work_loop,
    .work_loop_add_event_source = add_event_source,
    .work_loop_remove_event_source = remove_event_source,
    .event_source_enable = event_source_enable,
    .timer_arm = timer_arm,
    .timer_cancel = timer_cancel,
    .release_object = release_object,
    .timestamp = timestamp,
    .dispatch_keyboard_event = dispatch_keyboard_event,
    .log = log_message,
    .bridge_physical_address = 0x0b000000u,
    .poll_interval_us = 10000u
};

int main(void)
{
    assert(native_input_start(&service_object, &fake));

    /* QEMU bridge contract: bit 0 = Power, bit 1 = Home, sequence increments
     * only when the complete button state changes. */
    fake.bridge[0] = 3;
    fake.bridge[1] = 1;
    native_input_tick(&service_object, &timer_object);
    assert(fake.calls == 2);
    assert(fake.usage[0] == 0x30 && fake.pressed[0] == 1);
    assert(fake.usage[1] == 0x40 && fake.pressed[1] == 1);

    /* Polling the same full-state snapshot must not duplicate key-down. */
    native_input_tick(&service_object, &timer_object);
    assert(fake.calls == 2);

    /* Release Home through a QEMU-style state update; Power remains held. */
    fake.bridge[0] = 1;
    fake.bridge[1] = 2;
    native_input_tick(&service_object, &timer_object);
    assert(fake.calls == 3);
    assert(fake.usage[2] == 0x40 && fake.pressed[2] == 0);

    /* A provider stop must release a held key before dropping the HID service. */
    native_input_shutdown();
    assert(fake.calls == 4);
    assert(fake.usage[3] == 0x30 && fake.pressed[3] == 0);
    assert(fake.cancelled == 1 && fake.removed == 1 && fake.released == 1);
    native_input_shutdown();
    assert(fake.calls == 4 && fake.cancelled == 1 && fake.released == 1);

    puts("native_input_service_test: PASS");
    return 0;
}
