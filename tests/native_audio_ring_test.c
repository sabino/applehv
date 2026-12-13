/* SPDX-License-Identifier: MIT */
#include "ring.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t bytes[64];
    uint32_t length, calls, allowance;
    int overaccept;
} Sink;

static uint32_t collect(void *context, const uint8_t *samples,
                        uint32_t offered, uint32_t frame_bytes)
{
    Sink *sink = context;
    ++sink->calls;
    if (sink->overaccept) return offered + 1;
    uint32_t n = offered < sink->allowance ? offered : sink->allowance;
    assert(sink->length + n * frame_bytes <= sizeof(sink->bytes));
    memcpy(sink->bytes + sink->length, samples, n * frame_bytes);
    sink->length += n * frame_bytes;
    sink->allowance -= n;
    return n;
}

int main(void)
{
    uint8_t memory[20], before[20];
    for (unsigned i = 0; i < sizeof(memory); ++i) memory[i] = (uint8_t)(i + 1);
    memcpy(before, memory, sizeof(memory));
    AhvAudioRing ring = {memory + 2, 16, 4, 4, 3, 0};
    Sink sink = {.allowance = 4};
    AhvAudioDrain result = ahv_audio_drain(&ring, 3, collect, &sink);
    const uint8_t wanted[] = {15,16,17,18,3,4,5,6,7,8,9,10};
    assert(result.result == AHV_AUDIO_OK && result.completed_frames == 3);
    assert(sink.calls == 2 && sink.length == sizeof(wanted));
    assert(memcmp(sink.bytes, wanted, sizeof(wanted)) == 0);
    assert(ring.position == 2 && ring.completed_frames == 3);
    assert(memcmp(memory + 10, before + 10, 4) == 0);
    assert(memory[0] == 1 && memory[1] == 2 && memory[18] == 19 && memory[19] == 20);
    for (unsigned i = 2; i < 18; ++i)
        if (i < 10 || i >= 14) assert(memory[i] == 0);

    /* Zero-filled retired frames yield silence if no producer refills them. */
    sink = (Sink){.allowance = 4};
    result = ahv_audio_drain(&ring, 4, collect, &sink);
    assert(result.result == AHV_AUDIO_OK && sink.length == 16);
    assert(memcmp(sink.bytes, before + 10, 4) == 0);
    for (unsigned i = 4; i < 16; ++i) assert(sink.bytes[i] == 0);

    /* Partial acceptance keeps pending bytes and commits only the prefix. */
    memcpy(memory, before, sizeof(memory));
    ring.position = 0;
    sink = (Sink){.allowance = 1};
    result = ahv_audio_drain(&ring, 3, collect, &sink);
    assert(result.result == AHV_AUDIO_BACKPRESSURE && result.completed_frames == 1);
    assert(ring.position == 1 && ring.completed_frames == 8);
    assert(memcmp(memory + 6, before + 6, 12) == 0);
    memcpy(before, memory, sizeof(memory));
    uint64_t completed = ring.completed_frames;
    result = ahv_audio_drain(&ring, 3, collect, &sink);
    assert(result.result == AHV_AUDIO_BACKPRESSURE && result.completed_frames == 0);
    assert(ring.completed_frames == completed && memcmp(memory, before, 20) == 0);

    sink = (Sink){.overaccept = 1};
    result = ahv_audio_drain(&ring, 1, collect, &sink);
    assert(result.result == AHV_AUDIO_BAD_BACKEND && result.completed_frames == 0);
    assert(ring.completed_frames == completed && memcmp(memory, before, 20) == 0);
    sink = (Sink){.allowance = 4};
    ring.completed_frames = UINT64_MAX;
    assert(ahv_audio_drain(&ring, 1, collect, &sink).result == AHV_AUDIO_OVERFLOW);
    assert(sink.calls == 0 && memcmp(memory, before, 20) == 0);
    ring.completed_frames = 0;
    ring.buffer_bytes = 15;
    assert(ahv_audio_drain(&ring, 1, collect, &sink).result == AHV_AUDIO_INVALID);
    ring.buffer_bytes = 16;
    assert(ahv_audio_drain(&ring, 5, collect, &sink).result == AHV_AUDIO_INVALID);
    assert(ahv_audio_drain(&ring, 0, collect, &sink).result == AHV_AUDIO_OK);
    assert(sink.calls == 0);
    ring.samples = (uint8_t *)&ring;
    assert(ahv_audio_drain(&ring, 1, collect, &sink).result == AHV_AUDIO_INVALID);
    puts("NATIVE_AUDIO_RING_PASS");
    return 0;
}
