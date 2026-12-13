/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_INPUT_H
#define AHV_USB_INPUT_H
#include <stdint.h>
typedef struct {
    void *context;
    int (*read)(void *, uint8_t, uint8_t *);
    int (*write)(void *, uint8_t, uint8_t);
} AhvUsbInputIO;
typedef struct {
    AhvUsbInputIO io;
    uint8_t limit_before, bc_before, active, restore_pending;
} AhvUsbInput;
enum {
    AHV_USB_INPUT_OK = 0,
    AHV_USB_INPUT_ARGUMENT = -1,
    AHV_USB_INPUT_SOURCE = -2,
    AHV_USB_INPUT_IO = -3,
    AHV_USB_INPUT_RESTORE = -4
};
/* Explicit, reversible AXP803 experiment: 500 -> 900 mA only. Start with a
 * zero-initialized state. The caller
 * must supply an independently reviewed source budget, serialize PMIC I/O,
 * monitor this attachment with check(), and call end() before shutdown.
 * PMIC presence bits alone never authorize a larger input current.
 * Only REG35[7:4] and REG2C[0] change; other fields are preserved.
 * The ordinary battery sampler stays read-only and never calls this API. */
int ahv_usb_input_begin(AhvUsbInput *, const AhvUsbInputIO *,
                        uint32_t verified_source_ma);
/* A read, source or configuration failure initiates restoration. A failed
 * restoration leaves active set so a later check/end can retry it. */
int ahv_usb_input_check(AhvUsbInput *);
int ahv_usb_input_end(AhvUsbInput *);
#endif
