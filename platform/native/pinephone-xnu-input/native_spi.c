/* SPDX-License-Identifier: MIT */
/* A software SPI endpoint for the shared native Z2 responder. The generic
 * Apple nub and original Z2 parser remain in use. Samsung MMIO, DMA, IRQ,
 * clock and power function objects are never initialized or called here.
 * The Goodix backend stays powered; these flags control protocol sessions. */
#include <stdint.h>
#include <stddef.h>

#if AHV_Z2_LOGICAL_SPI
extern int ahv_touch_backend_ready(void);
extern void ahv_touch_controller_reset(void);
extern void ahv_touch_driver_setup_observe(void *);
static uint32_t logical_power, logical_clock, logical_select, logical_download;
static uint32_t published;
enum { UNSUPPORTED = 0xe00002c7u };

static int z2_object(void *self)
{
    return self && *(uintptr_t *)self == AHV_Z2_Z2_VTABLE;
}

int ahv_touch_spi_session_ready(void *nub)
{
    return published && logical_power && logical_clock && logical_select &&
           nub && *(uintptr_t *)nub == AHV_Z2_NUB_VTABLE;
}

int ahv_touch_spi_controller_start(void *self, void *provider)
{
    if (!self || !provider || *(uintptr_t *)self != AHV_Z2_CONTROLLER_VTABLE ||
        !ahv_touch_backend_ready()) return 0;
    if (!((int (*)(void *, void *))(uintptr_t)AHV_POWER_START)(self, provider))
        return 0;
    if (published) return 0;
    published = 1;
    ((void (*)(void *, void *))(uintptr_t)AHV_Z2_PUBLISH)(self, provider);
    ((void (*)(const char *, ...))(uintptr_t)AHV_INPUT_LOG)(
        "AppleHV touch: logical SPI children published\n");
    return 1;
}

int ahv_touch_spi_check_config(void *self, const uint8_t *config)
{
    if (!self || *(uintptr_t *)self != AHV_Z2_CONTROLLER_VTABLE || !config)
        return 0;
    const uint32_t *words = (const uint32_t *)config;
    /* One endpoint, byte words, and boolean mode fields. Periods are
     * protocol metadata; this endpoint does not program a Samsung clock. */
    return words[0] == 0u && words[1] > 0u && words[1] <= 1000000u &&
           config[8] <= 1u && config[9] <= 1u && config[10] <= 1u &&
           config[11] == 8u;
}

uint32_t ahv_z2_logical_setup(void *self)
{
    if (!z2_object(self) || !ahv_touch_backend_ready()) return 0;
    ahv_touch_driver_setup_observe(self);
    uintptr_t *source_slot = (uintptr_t *)((uintptr_t)self + AHV_Z2_SOURCE_OFFSET);
    if (*source_slot) return 1;
    uintptr_t workloop = *(uintptr_t *)((uintptr_t)self + AHV_Z2_WORKLOOP_OFFSET);
    if (!workloop) return 0;
    uintptr_t table = *(uintptr_t *)self;
    uintptr_t action = *(uintptr_t *)(table + AHV_Z2_CALLBACK_SLOT);
    /* IOInterruptEventSource explicitly supports a null hardware provider.
     * Its normal software wakeup still enters the original workloop. */
    uintptr_t source = ((uintptr_t (*)(void *, uintptr_t, void *, int))
        (uintptr_t)AHV_Z2_CREATE_INTERRUPT)(self, action, NULL, 0);
    if (!source) return 0;
    uintptr_t worktable = *(uintptr_t *)workloop;
    uint32_t result = ((uint32_t (*)(uintptr_t, uintptr_t))
        *(uintptr_t *)(worktable + AHV_Z2_WORKLOOP_ADD_SLOT))(workloop, source);
    if (result) {
        uintptr_t sourcetable = *(uintptr_t *)source;
        ((void (*)(uintptr_t))*(uintptr_t *)(sourcetable + AHV_POWER_RELEASE_SLOT))(source);
        return 0;
    }
    *source_slot = source;
    ((uint32_t (*)(void *, int))*(uintptr_t *)(table + AHV_Z2_ENABLE_SLOT))(self, 1);
    return 1;
}

uint32_t ahv_z2_logical_supports_power(void *self)
{
    return z2_object(self) && ahv_touch_backend_ready();
}

uint32_t ahv_z2_logical_power(void *self, uint32_t enabled)
{
    if (!z2_object(self) || (enabled && !ahv_touch_backend_ready())) return UNSUPPORTED;
    logical_power = !!enabled;
    if (!enabled) {
        logical_clock = logical_select = logical_download = 0;
        ahv_touch_controller_reset();
    }
    return 0;
}

uint32_t ahv_z2_logical_clock(void *self, uint32_t enabled)
{
    if (!z2_object(self) || (enabled && !logical_power)) return UNSUPPORTED;
    logical_clock = !!enabled;
    return 0;
}

uint32_t ahv_z2_logical_select(void *self, uint32_t enabled)
{
    if (!z2_object(self) || (enabled && !logical_power)) return UNSUPPORTED;
    logical_select = !!enabled;
    return 0;
}

uint32_t ahv_z2_logical_download(void *self, uint32_t enabled)
{
    if (!z2_object(self)) return UNSUPPORTED;
    logical_download = !!enabled;
    return 0;
}

uint32_t ahv_z2_logical_reset(void *self, uint32_t asserted)
{
    if (!z2_object(self) || !ahv_touch_backend_ready()) return UNSUPPORTED;
    *(uint8_t *)((uintptr_t)self + AHV_Z2_RESET_OFFSET) = !!asserted;
    logical_download = !!asserted;
    if (asserted) {
        *(uint8_t *)((uintptr_t)self + AHV_Z2_READY_OFFSET) = 0;
        ahv_touch_controller_reset();
    }
    return 0;
}
#endif
