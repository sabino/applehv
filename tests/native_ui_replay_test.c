#include <assert.h>
#include <stdio.h>
#include "../platform/native/pinephone-xnu-input/ui_replay.h"

int main(void)
{
    const AhvUiReplayEvent events[] = {
        {100,1,0,1,1}, {80,0x80000101u,0,0,0},
        {80,0x80000102u,0,0,0}, {80,1,0,0,0}, {100,1,0,1,2}
    };
    AhvUiReplay r; AhvUiReplayEvent out;
    ahv_ui_replay_init(&r,events,5);
    assert(!ahv_ui_replay_poll(&r,1000,0,0,0,&out) && !r.started);
    assert(!ahv_ui_replay_poll(&r,2000,1,0,0,&out));
    assert(!ahv_ui_replay_poll(&r,2099,1,0,0,&out));
    assert(ahv_ui_replay_poll(&r,2100,1,0,0,&out) && out.boundary==1);
    assert(!ahv_ui_replay_poll(&r,2200,1,1,0,&out));
    assert(ahv_ui_replay_poll(&r,2300,1,0,0,&out) && out.touch==0x80000101u);
    assert(!ahv_ui_replay_poll(&r,2400,1,1,1,&out));
    assert(!ahv_ui_replay_poll(&r,2400,1,0,0,&out));
    assert(ahv_ui_replay_poll(&r,5000,1,0,1,&out) && out.touch==0x80000102u);
    /* A long stall emits one event, then preserves the next minimum delay. */
    assert(!ahv_ui_replay_poll(&r,5001,1,0,2,&out));
    assert(ahv_ui_replay_poll(&r,5080,1,0,2,&out) && out.touch==1);
    assert(!ahv_ui_replay_poll(&r,5200,1,1,3,&out));
    assert(ahv_ui_replay_poll(&r,5300,1,0,4,&out) && out.boundary==2);
    assert(!ahv_ui_replay_poll(&r,10000,1,0,5,&out));
    ahv_ui_replay_init(&r,0,0);
    assert(!ahv_ui_replay_poll(&r,0,1,0,0,&out));
    assert(!ahv_ui_replay_poll(0,0,1,0,0,&out));
    puts("native_ui_replay_test: PASS");
    return 0;
}
