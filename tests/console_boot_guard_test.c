/* SPDX-License-Identifier: MIT */
#include "../platform/native/pinephone-xnu-console/boot_guard.h"

#include <assert.h>
#include <stddef.h>

static AhvBootGuardResult feed(AhvBootGuard *guard, const char *text)
{
    AhvBootGuardResult result = AHV_BOOT_GUARD_CONTINUE;
    for (size_t index = 0; text[index] != '\0'; ++index) {
        result = ahv_boot_guard_feed(guard, (uint8_t)text[index]);
        if (result != AHV_BOOT_GUARD_CONTINUE) {
            break;
        }
    }
    return result;
}

int main(void)
{
    AhvBootGuard guard;
    assert(!ahv_boot_guard_init(NULL, "iBoot version:", 14, 192, 2048));
    assert(!ahv_boot_guard_init(&guard, NULL, 14, 192, 2048));
    assert(!ahv_boot_guard_init(&guard, "x", 0, 192, 2048));
    assert(!ahv_boot_guard_init(&guard, "x", 2, 1, 2048));
    assert(!ahv_boot_guard_init(&guard, "x", 1, 192, 191));
    assert(ahv_boot_guard_init(&guard, "iBoot version:", 14, 192, 2048));
    assert(feed(&guard, "Darwin Kernel Version 9\n") == AHV_BOOT_GUARD_CONTINUE);
    assert(feed(&guard, "iBoot version:") == AHV_BOOT_GUARD_CONTINUE);
    assert(feed(&guard, " iBoot-204.3.14") == AHV_BOOT_GUARD_CONTINUE);
    assert(ahv_boot_guard_feed(&guard, '\n') == AHV_BOOT_GUARD_MATCHED);
    assert(ahv_boot_guard_feed(&guard, 'x') == AHV_BOOT_GUARD_MATCHED);

    assert(ahv_boot_guard_init(&guard, "iBoot version:", 14, 192, 2048));
    assert(feed(&guard, "earlier\n\r\riBoot version: iBoot-204.3.14\r") ==
           AHV_BOOT_GUARD_MATCHED);

    assert(ahv_boot_guard_init(&guard, "iBoot version:", 14, 192, 2048));
    assert(feed(&guard, "prefix iBoot version: no match\n") ==
           AHV_BOOT_GUARD_CONTINUE);
    assert(feed(&guard, "iBoot version: yes\n") == AHV_BOOT_GUARD_MATCHED);

    assert(ahv_boot_guard_init(&guard, "iBoot version:", 14, 16, 64));
    assert(feed(&guard, "unrelated line that is too long") ==
           AHV_BOOT_GUARD_LIMIT);

    assert(ahv_boot_guard_init(&guard, "iBoot version:", 14, 16, 32));
    assert(feed(&guard, "aaaaaaaaaaaaaaa\n") == AHV_BOOT_GUARD_CONTINUE);
    assert(feed(&guard, "bbbbbbbbbbbbbbb\n") == AHV_BOOT_GUARD_CONTINUE);
    assert(ahv_boot_guard_feed(&guard, 'c') == AHV_BOOT_GUARD_LIMIT);
    assert(ahv_boot_guard_feed(NULL, 'x') == AHV_BOOT_GUARD_LIMIT);
    return 0;
}
