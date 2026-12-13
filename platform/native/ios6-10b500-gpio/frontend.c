/* SPDX-License-Identifier: MIT */
#include "frontend.h"

enum { HARDWARE = 1, FRONTEND = 2, FUNCTION = 4, CONTROLLER = 8 };

void ios6_gpio_cleanup(Ios6GpioState *s, const Ios6GpioOps *api, void *owner)
{
    if (!owner || s->owner != owner) return;
    s->phase = 0; /* Fail requests before removing registry visibility. */
    if (s->resources & FUNCTION) api->remove_function(owner);
    if (s->resources & CONTROLLER) api->remove_controller(s->name, owner);
    if (s->resources & HARDWARE) api->restore_hardware(owner);
    if (s->resources & FRONTEND) api->restore_frontend(owner);
    s->resources = 0;
    s->owner = 0;
    s->name = 0;
}

int ios6_gpio_prepare(Ios6GpioState *s, const Ios6GpioOps *api,
                      void *owner, void *provider)
{
    if (!owner || !provider || s->owner) return 0;
    s->owner = owner;
    s->phase = 1;
    /* prepare may write owned fields before its final readback fails. */
    s->resources = HARDWARE;
    if (!api->prepare(owner, provider, &s->name) || !s->name) goto fail;
    if (api->lookup_controller(s->name)) goto fail;
    s->resources |= FRONTEND;
    if (!api->install(owner)) goto fail;
    s->resources |= FUNCTION;
    if (!api->publish_function(owner, provider)) goto fail;
    s->resources |= CONTROLLER;
    api->register_controller(s->name, owner);
    if (api->lookup_controller(s->name) != owner) goto fail;
    s->phase = 2;
    api->publish_service(owner);
    return 1;
fail:
    ios6_gpio_cleanup(s, api, owner);
    return 0;
}

int32_t ios6_gpio_create(void *symbol, void *creation_symbol, void **output)
{
    if (!creation_symbol || symbol != creation_symbol)
        return IOS6_GPIO_UNSUPPORTED;
    if (output) *output = 0;
    /* Unsupported here constructs a generic stock AppleARMFunction fallback.
     * A missing signal must return an ordinary failure and no object. */
    return IOS6_GPIO_ERROR;
}
