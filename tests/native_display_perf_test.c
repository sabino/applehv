#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "../platform/native/pinephone-xnu-display/perf.h"

int main(void)
{
    AhvDisplayPerfSamples gaps = {0}, late = {0};
    AhvDisplayPerfDeadline timer = {0};
    /* Retain a two-second frame and sums beyond 32-bit counter range. */
    ahv_display_perf_sample(&gaps, 0, 48000000, 48000000);
    ahv_display_perf_sample(&gaps, 48000000, 5000000000ULL, 4952000000ULL);
    assert(gaps.count == 2 && gaps.begin == 0 && gaps.end == 5000000000ULL);
    assert(gaps.sum == 5000000000ULL && gaps.min == 48000000);
    assert(gaps.max == 4952000000ULL);
    ahv_display_perf_reset(&gaps);
    ahv_display_perf_sample(&gaps, 600, 610, 10);
    assert(gaps.count == 1 && gaps.begin == 600 && gaps.sum == 10);
    assert(gaps.min == 10 && gaps.max == 10);
    assert(!ahv_display_perf_fire(&timer, &late, 10));
    ahv_display_perf_arm(&timer, 100, 20, 0);
    assert(ahv_display_perf_fire(&timer, &late, 127));
    assert(late.count == 1 && late.sum == 7 && late.begin == 120);
    assert(!ahv_display_perf_fire(&timer, &late, 150));
    ahv_display_perf_arm(&timer, 200, 20, 0);
    assert(ahv_display_perf_fire(&timer, &late, 219));
    assert(late.count == 2 && late.sum == 7 && late.min == 0 && late.max == 7);
    ahv_display_perf_arm(&timer, 300, 20, -1);
    assert(!ahv_display_perf_fire(&timer, &late, 900));
    ahv_display_perf_arm(&timer, 400, 20, 0);
    ahv_display_perf_arm(&timer, 500, 20, 0);
    assert(ahv_display_perf_fire(&timer, &late, 520));
    assert(late.count == 3 && late.sum == 7);
    timer.armed = 0; /* Cancellation invalidates the pending deadline. */
    assert(!ahv_display_perf_fire(&timer, &late, 1000));
    puts("native_display_perf_test: PASS");
    return 0;
}
