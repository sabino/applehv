/* SPDX-License-Identifier: MIT
 * Minimal AArch32 EABI clear helper emitted for the original card state.
 */
#include <stddef.h>
#include <stdint.h>

void __aeabi_memclr4(void *address, size_t bytes)
{
    uint32_t *words = address;

    while (bytes >= sizeof(*words)) {
        *words++ = 0;
        bytes -= sizeof(*words);
    }
    uint8_t *tail = (uint8_t *)words;
    while (bytes--) {
        *tail++ = 0;
    }
}
