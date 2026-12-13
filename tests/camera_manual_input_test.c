/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "camera_backend.h"
void ahv_camera_ui_start(void *, void *, AhvCameraPrint);
void ahv_camera_ui_stop(void);
static unsigned messages;
static void print(const char *format, ...)
{
    char buffer[80]; va_list args;
    va_start(args, format); vsnprintf(buffer, sizeof buffer, format, args); va_end(args);
    assert(!strcmp(buffer, "AppleHV camera UI: manual input only\n")); messages++;
}
int main(void)
{
    unsigned owner = 0x1234, loop = 0x5678;
    ahv_camera_ui_stop(); ahv_camera_ui_start(NULL, NULL, NULL);
    for (unsigned i = 0; i < 100; i++) {
        ahv_camera_ui_start(&owner, &loop, print); ahv_camera_ui_stop();
    }
    assert(messages == 100 && owner == 0x1234 && loop == 0x5678);
    return 0;
}
