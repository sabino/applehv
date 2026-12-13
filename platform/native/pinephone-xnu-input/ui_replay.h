/* SPDX-License-Identifier: MIT */
#ifndef AHV_UI_REPLAY_H
#define AHV_UI_REPLAY_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t delay_ms, touch, keys;
    uint8_t phase, boundary; /* 1 = phase start, 2 = phase end, 0 = input. */
} AhvUiReplayEvent;
typedef struct {
    const AhvUiReplayEvent *events;
    size_t count, index;
    uint64_t deadline_ms;
    uint32_t touch, keys, frame_baseline;
    uint8_t started, waiting_frame;
} AhvUiReplay;

void ahv_ui_replay_init(AhvUiReplay *replay,
                        const AhvUiReplayEvent *events, size_t count);
/* Time starts when the real input consumer is ready. Never skip events or
 * overwrite a touch packet waiting for driver acknowledgement. Delay from the
 * previous delivered event, so CPU stalls cannot collapse a whole gesture into
 * a single poll. Returns one event at most, or zero while waiting. */
int ahv_ui_replay_poll(AhvUiReplay *replay, uint64_t now_ms, int ready,
                       int pending, uint32_t frames_read, AhvUiReplayEvent *event);
#endif
