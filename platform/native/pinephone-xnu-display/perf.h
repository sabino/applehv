#ifndef AHV_DISPLAY_PERF_H
#define AHV_DISPLAY_PERF_H
#include <stdint.h>

/* Raw counter ticks. Keep long frames and 64-bit sums; convert using the
 * measured counter frequency in the offline report. */
typedef struct {
    uint64_t begin, end, sum, min, max;
    uint32_t count;
} AhvDisplayPerfSamples;

static inline void ahv_display_perf_reset(AhvDisplayPerfSamples *s)
{
    s->count = 0;
    s->sum = 0;
    s->max = 0;
}

static inline void ahv_display_perf_sample(AhvDisplayPerfSamples *s,
                                           uint64_t begin, uint64_t end,
                                           uint64_t value)
{
    if (!s->count) { s->begin = begin; s->min = value; }
    else if (value < s->min) s->min = value;
    if (value > s->max) s->max = value;
    s->end = end;
    s->sum += value;
    ++s->count;
}

typedef struct { uint64_t deadline; uint32_t armed; } AhvDisplayPerfDeadline;

static inline void ahv_display_perf_arm(AhvDisplayPerfDeadline *d,
                                        uint64_t now, uint64_t delay_ticks,
                                        int arm_status)
{
    d->deadline = now + delay_ticks;
    d->armed = arm_status == 0;
}

/* Call at callback entry, before the callback's own rendering or logging.
 * An early callback contributes zero lateness; an unarmed callback contributes
 * no sample. Each successful arm is consumed once. */
static inline int ahv_display_perf_fire(AhvDisplayPerfDeadline *d,
                                        AhvDisplayPerfSamples *s, uint64_t now)
{
    if (!d->armed) return 0;
    d->armed = 0;
    ahv_display_perf_sample(s, d->deadline, now,
                            now > d->deadline ? now - d->deadline : 0);
    return 1;
}
#endif
