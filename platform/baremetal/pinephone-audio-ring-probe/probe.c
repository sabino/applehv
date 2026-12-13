/* SPDX-License-Identifier: MIT
 * Original no-Apple A32 ring-to-RAM sink diagnostic. No sound device used.
 */
#include "ring.h"
#include <stdint.h>

static uint8_t samples[16];
static uint32_t written;
static uint32_t allowance;
static volatile uint8_t *const sink_memory = (void *)0x56000000u;

static void puts_uart(const char *text)
{
    while (*text) *(volatile uint32_t *)0x01c28000u = (uint8_t)*text++;
}
void fault_main(void) { puts_uart("NATIVE_AUDIO_RING_FAULT\n"); }
void irq_main(void) { fault_main(); }
static uint32_t consume(void *context, const uint8_t *data,
                         uint32_t frames, uint32_t frame_bytes)
{
    (void)context;
    if (frames > allowance) frames = allowance;
    if (frame_bytes != 4 || written + frames * 4 > 12) return frames + 1;
    for (uint32_t i = 0; i < frames * 4; ++i) sink_memory[written++] = data[i];
    allowance -= frames;
    return frames;
}
void probe_main(void)
{
    uint32_t cpsr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    if ((cpsr & 0xffu) != 0xd3u) { fault_main(); return; }
    puts_uart("NATIVE_AUDIO_RING_A32_BEGIN\n");
    for (uint32_t i = 0; i < 16; ++i) {
        samples[i] = (uint8_t)(i + 1);
        sink_memory[i] = 0xa5;
    }
    written = 0;
    allowance = 2;
    AhvAudioRing ring = {samples, sizeof(samples), 4, 4, 3, 0};
    AhvAudioDrain result = ahv_audio_drain(&ring, 3, consume, 0);
    if (result.result != AHV_AUDIO_BACKPRESSURE || result.completed_frames != 2 ||
        ring.position != 1 || ring.completed_frames != 2 || written != 8) goto fail;
    result = ahv_audio_drain(&ring, 1, consume, 0);
    if (result.result != AHV_AUDIO_BACKPRESSURE || result.completed_frames != 0 ||
        ring.position != 1 || written != 8) goto fail;
    allowance = 1;
    result = ahv_audio_drain(&ring, 1, consume, 0);
    if (result.result != AHV_AUDIO_OK || result.completed_frames != 1 ||
        ring.position != 2 || ring.completed_frames != 3 || written != 12) goto fail;
    for (uint32_t i = 0; i < 16; ++i) {
        uint8_t expected = i >= 8 && i < 12 ? (uint8_t)(i + 1) : 0;
        if (samples[i] != expected) goto fail;
        uint8_t output = i < 4 ? (uint8_t)(i + 13) :
                         i < 12 ? (uint8_t)(i - 3) : 0xa5;
        if (sink_memory[i] != output) goto fail;
    }
    __asm__ volatile("dsb sy" ::: "memory");
    puts_uart("NATIVE_AUDIO_RING_A32_PASS\n");
    return;
fail:
    puts_uart("NATIVE_AUDIO_RING_FAIL\n");
}
