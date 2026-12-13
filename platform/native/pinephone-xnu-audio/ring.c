/* SPDX-License-Identifier: MIT */
#include "ring.h"

AhvAudioDrain ahv_audio_drain(AhvAudioRing *ring, uint32_t frame_budget,
                             AhvAudioSink sink, void *context)
{
    AhvAudioDrain out = {AHV_AUDIO_INVALID, 0};
    if (ring == NULL || sink == NULL || ring->samples == NULL ||
        ring->capacity_frames == 0 || ring->frame_bytes == 0 ||
        ring->position >= ring->capacity_frames ||
        frame_budget > ring->capacity_frames) {
        return out;
    }
    uint64_t span = (uint64_t)ring->capacity_frames * ring->frame_bytes;
    uintptr_t begin = (uintptr_t)ring->samples;
    uintptr_t metadata = (uintptr_t)ring;
    if (span > ring->buffer_bytes || span > UINTPTR_MAX - begin ||
        sizeof(*ring) > UINTPTR_MAX - metadata) {
        return out;
    }
    if (begin < metadata + sizeof(*ring) && metadata < begin + (uintptr_t)span) {
        return out;
    }
    if (frame_budget > UINT64_MAX - ring->completed_frames) {
        out.result = AHV_AUDIO_OVERFLOW;
        return out;
    }
    out.result = AHV_AUDIO_OK;
    while (out.completed_frames < frame_budget) {
        uint32_t count = ring->capacity_frames - ring->position;
        uint32_t remaining = frame_budget - out.completed_frames;
        if (count > remaining) count = remaining;
        uint8_t *samples = ring->samples + (size_t)ring->position * ring->frame_bytes;
        uint32_t accepted = sink(context, samples, count, ring->frame_bytes);
        if (accepted > count) {
            out.result = AHV_AUDIO_BAD_BACKEND;
            return out;
        }
        size_t bytes = (size_t)accepted * ring->frame_bytes;
        for (size_t i = 0; i < bytes; ++i) samples[i] = 0;
        ring->position += accepted;
        if (ring->position == ring->capacity_frames) ring->position = 0;
        ring->completed_frames += accepted;
        out.completed_frames += accepted;
        if (accepted < count) {
            out.result = AHV_AUDIO_BACKPRESSURE;
            return out;
        }
    }
    return out;
}
