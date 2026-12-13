/* SPDX-License-Identifier: MIT */
#include "console.h"

void
ahv_console_tee_dispatch(const AhvConsoleTeeBindings *bindings,
                         uint32_t unit, uint32_t line, char character)
{
    uint32_t byte = (uint8_t)character;

    if (bindings == 0) {
        return;
    }
    if (bindings->serial_putc != 0) {
        bindings->serial_putc((int)byte);
    }
    if (bindings->video_putc != 0) {
        bindings->video_putc(unit, line, byte);
    }
}

void
ahv_console_tee_putc(uint32_t unit, uint32_t line, char character)
{
    ahv_console_tee_dispatch(&ahv_console_tee_bindings, unit, line, character);
}
