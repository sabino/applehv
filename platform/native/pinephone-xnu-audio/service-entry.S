/* SPDX-License-Identifier: MIT */
.syntax unified
.thumb
.text

.macro AUDIO_ENTRY name, body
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

AUDIO_ENTRY native_audio_parent_start, ahv_audio_service_parent_start_body
AUDIO_ENTRY native_audio_play, ahv_audio_service_play_body
AUDIO_ENTRY native_audio_stop, ahv_audio_service_stop_body
AUDIO_ENTRY native_audio_memory, ahv_audio_service_memory_body
AUDIO_ENTRY native_audio_free, ahv_audio_service_free_body
