/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_XNU_CONSOLE_H
#define APPLEHV_PINEPHONE_XNU_CONSOLE_H

#include <stdint.h>

typedef struct {
    void (*video_putc)(uint32_t unit, uint32_t line, uint32_t character);
    void (*serial_putc)(int character);
} AhvConsoleTeeBindings;

/* Supplied as a constant private binding table; this module has no addresses. */
extern const AhvConsoleTeeBindings ahv_console_tee_bindings;

/* Preserve the input byte and call serial first, then video, when present. */
void ahv_console_tee_dispatch(const AhvConsoleTeeBindings *bindings,
                              uint32_t unit, uint32_t line, char character);

/* Target wrapper bound to ahv_console_tee_bindings. */
void ahv_console_tee_putc(uint32_t unit, uint32_t line, char character);

/* Legacy Thumb entry: r0=unit, r1=line, r2=character. */
void ahv_console_tee_entry(void);

#endif
