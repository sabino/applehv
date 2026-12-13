/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_NATIVE_AUDIO_RING_H
#define APPLEHV_NATIVE_AUDIO_RING_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t *samples;
    size_t buffer_bytes;
    uint32_t capacity_frames;
    uint32_t frame_bytes;
    uint32_t position;
    uint64_t completed_frames;
} AhvAudioRing;

typedef enum {
    AHV_AUDIO_OK = 0,
    AHV_AUDIO_BACKPRESSURE = 1,
    AHV_AUDIO_INVALID = -1,
    AHV_AUDIO_OVERFLOW = -2,
    AHV_AUDIO_BAD_BACKEND = -3
} AhvAudioResult;

typedef struct {
    AhvAudioResult result;
    uint32_t completed_frames;
} AhvAudioDrain;

/* Synchronously copy/consume up to offered frames and return the accepted
 * count. A DMA backend must copy into separately owned staging memory before
 * accepting: accepted source bytes are immediately cleared. Zero means
 * backpressure, not successful playback. Never retain the source pointer,
 * mutate ring metadata, reenter drain, or accept more than offered. */
typedef uint32_t (*AhvAudioSink)(void *context, const uint8_t *samples,
                                uint32_t offered, uint32_t frame_bytes);

/* Consume at most one ring traversal, split at wrap, retiring and clearing
 * only accepted frames. Previously accepted progress remains committed if a
 * later span stalls/fails. Caller serializes producers/consumer and provides
 * frame budget, sample format/rate, clock, cache maintenance and backend.
 * completed_frames counts backend acceptance, not physical DAC playback.
 * This primitive does not implement the IOAudio2 shared status-page ABI. */
AhvAudioDrain ahv_audio_drain(AhvAudioRing *ring, uint32_t frame_budget,
                             AhvAudioSink sink, void *context);

#endif
