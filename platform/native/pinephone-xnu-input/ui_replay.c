/* SPDX-License-Identifier: MIT */
#include "ui_replay.h"

void ahv_ui_replay_init(AhvUiReplay *r, const AhvUiReplayEvent *events, size_t count)
{
    r->events = events; r->count = count; r->index = 0;
    r->deadline_ms = 0; r->touch = 1; r->keys = 0;
    r->frame_baseline = 0; r->started = 0; r->waiting_frame = 0;
}

int ahv_ui_replay_poll(AhvUiReplay *r, uint64_t now, int ready,
                       int pending, uint32_t frames_read, AhvUiReplayEvent *out)
{
    if (!r || !out || !r->events || !r->count || r->index == r->count) return 0;
    if (!r->started) {
        if (!ready) return 0;
        r->started = 1;
        r->deadline_ms = now + r->events[0].delay_ms;
    }
    if (r->waiting_frame) {
        if (pending || frames_read == r->frame_baseline) return 0;
        r->waiting_frame = 0;
    }
    if (now < r->deadline_ms) return 0;
    const AhvUiReplayEvent *e = r->events + r->index;
    if (pending && e->touch != r->touch) return 0;
    if (e->touch != r->touch && ((e->touch | r->touch) & 0x80000000u)) {
        r->waiting_frame = 1;
        r->frame_baseline = frames_read;
    }
    r->touch = e->touch; r->keys = e->keys;
    *out = *e;
    if (++r->index < r->count)
        r->deadline_ms = now + r->events[r->index].delay_ms;
    return 1;
}
