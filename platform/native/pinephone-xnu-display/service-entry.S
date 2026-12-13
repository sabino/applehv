/* SPDX-License-Identifier: MIT */
.syntax unified
.thumb
.text

.macro SERVICE_ENTRY name, body
.global \name
.thumb_func
\name:
    push {r4, r9, lr}
    mov r4, sp
    bic r12, r4, #7
    mov sp, r12
    bl \body
    mov sp, r4
    pop {r4, r9, pc}
.endm

SERVICE_ENTRY native_display_start, ahv_display_service_start_body
SERVICE_ENTRY native_display_stop, ahv_display_service_stop_body
SERVICE_ENTRY native_display_setup, ahv_display_service_setup_body
SERVICE_ENTRY native_display_kick, ahv_display_service_kick_body
SERVICE_ENTRY native_display_validate, ahv_display_service_validate_body
SERVICE_ENTRY native_display_power, ahv_display_service_power_body
SERVICE_ENTRY native_display_default, ahv_display_service_default_body
SERVICE_ENTRY native_display_register_write, ahv_display_service_register_write_body
SERVICE_ENTRY native_display_register_read, ahv_display_service_register_read_body
SERVICE_ENTRY native_display_tick, ahv_display_service_tick_body
SERVICE_ENTRY native_display_set_properties, ahv_display_service_set_properties_body
SERVICE_ENTRY native_display_gamma, ahv_display_service_gamma_body
