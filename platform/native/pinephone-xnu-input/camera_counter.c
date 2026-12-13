/* SPDX-License-Identifier: MIT */
#include "camera_counter.h"
uint64_t ahv_camera_stable_counter(uint64_t (*read)(void *), void *context,
                                   AhvCameraCounter *s)
{
    if (!read || !s) return 0;
    for (unsigned attempt=0;attempt<150;++attempt) {
        uint64_t value=read(context);
        unsigned low=(unsigned)value&511u;
        if (low!=0 && low!=511 && value>=s->last) {
            s->last=value;return value;
        }
        ++s->rejected;
    }
    ++s->exhausted;
    return s->last;
}
