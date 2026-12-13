/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_IOS6_GPIO_FRONTEND_H
#define APPLEHV_IOS6_GPIO_FRONTEND_H
#include <stdint.h>

#define IOS6_GPIO_ERROR ((int32_t)0xe00002bcu)
#define IOS6_GPIO_UNSUPPORTED ((int32_t)0xe00002c7u)

/* Empty client admission: publication never promises a functioning legacy pin
 * or interrupt. Kernel bindings live in native.c, separate from this policy. */
typedef struct {
    void *owner;
    void *name;
    uint32_t phase;
    uint32_t resources;
} Ios6GpioState;

typedef struct {
    int (*prepare)(void *owner, void *provider, void **name);
    int (*install)(void *owner);
    int (*publish_function)(void *owner, void *provider);
    void *(*lookup_controller)(void *name);
    void (*register_controller)(void *name, void *owner);
    void (*remove_function)(void *owner);
    void (*remove_controller)(void *name, void *owner);
    void (*restore_hardware)(void *owner);
    void (*restore_frontend)(void *owner);
    void (*publish_service)(void *owner);
} Ios6GpioOps;

int ios6_gpio_prepare(Ios6GpioState *, const Ios6GpioOps *, void *, void *);
void ios6_gpio_cleanup(Ios6GpioState *, const Ios6GpioOps *, void *);
int32_t ios6_gpio_create(void *symbol, void *creation_symbol, void **output);
#endif
