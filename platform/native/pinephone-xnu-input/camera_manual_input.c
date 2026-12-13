/* SPDX-License-Identifier: MIT */
/* Production camera input policy. Camera setup owns no synthetic HID/touch
 * state or UI timer. Private gesture trials must link their own explicit
 * diagnostic implementation instead of this translation unit. */
#include "camera_backend.h"
void ahv_camera_ui_start(void *owner, void *loop, AhvCameraPrint print)
{
    (void)owner;
    (void)loop;
    if (print) print("AppleHV camera UI: manual input only\n");
}
void ahv_camera_ui_stop(void)
{
    /* This policy never acquired a UI timer or modified input state. */
}
