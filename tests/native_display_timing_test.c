/* SPDX-License-Identifier: MIT */
/* Reuse the established pixel/ownership callbacks; add a deterministic clock.
 * Including service.c here exposes its trial-only counters to this fixture. */
#include <stdarg.h>
#include <stdint.h>
static int capture_timing_log(const char *, va_list);
#define main existing_console_fixture_main
#define scanout mock_scanout
#include "timing_fixture.h"
#undef scanout
#undef main
#include "../platform/native/pinephone-xnu-display/service.c"

static uint64_t fake_counter;
static uint32_t fake_frequency = 24000000u;
static uint32_t header_count, first_report_frames, reported_hz;
uint64_t ahv_display_perf_test_counter(void) { return fake_counter++; }
uint32_t ahv_display_perf_test_frequency(void) { return fake_frequency; }

static int capture_timing_log(const char *format, va_list arguments)
{
    fake_counter += 10u; /* Observe report-call cost without real UART output. */
    if (strstr(format, "AppleHV display perf: frames=") != NULL) {
        uint32_t frames = va_arg(arguments, unsigned int);
        (void)va_arg(arguments, unsigned int);
        (void)va_arg(arguments, unsigned int);
        reported_hz = va_arg(arguments, unsigned int);
        if (!header_count++) first_report_frames = frames;
    }
    return 0;
}

int main(void)
{
    static uint32_t display_words[0x200u / sizeof(uint32_t)];
    static uint8_t swap[0x90u];
    void *display = display_words;
    assert((uintptr_t)display <= UINT32_MAX);
    WORD(display, 0x54) = (uintptr_t)&context_object;
    memset(mock_scanout, 0x5a, sizeof(mock_scanout));
    memset(default_pixels, 0x31, sizeof(default_pixels));
    ahv_display_service_stop_body(display, NULL);
    assert(ahv_display_service_start_body(display, NULL));
    ahv_display_service_setup_body(display);
    void *head = (uint8_t *)display + SWAP_QUEUE;
    for (uint32_t n = 0; n < 64u; ++n) {
        if (n == 1u) fake_counter += 5000000000ULL;
        if (n >= 2u) ++default_pixels[0];
        init_swap(swap, head, default_surface);
        WORD(display, SWAP_QUEUE) = (uintptr_t)swap;
        ahv_display_service_kick_body(display);
        assert_scanout_matches(default_pixels);
    }
    assert(perf_samples[PERF_TOTAL].count == 64u);
    assert(perf_samples[PERF_SOURCE].count == 64u);
    assert(perf_samples[PERF_SOURCE].sum == 64u * 480u);
    assert(perf_samples[PERF_EXPAND].sum == 64u * 480u);
    assert(perf_samples[PERF_SYNC].sum == 64u);
    assert(perf_samples[PERF_COMPLETE].sum == 64u);
    assert(perf_samples[PERF_GAP].count == 63u);
    assert(perf_samples[PERF_GAP].max > UINT32_MAX);
    assert(perf_source_frames == 64u && perf_changed_samples == 62u);
    assert(perf_reports == 2u && perf_samples[PERF_LOG].count == 2u);
    assert(first_report_frames == 4u && header_count == 2u);
    assert(reported_hz == 24000000u && perf_samples[PERF_LOG].sum >= 160u);
    fake_frequency = 24000001u; /* Prove the header reads the supplied frequency. */
    /* A null fill is a presentation, not a source read or changed-source sample. */
    init_swap(swap, head, NULL);
    WORD(display, SWAP_QUEUE) = (uintptr_t)swap;
    ahv_display_service_kick_body(display);
    assert(perf_samples[PERF_TOTAL].count == 65u);
    assert(perf_samples[PERF_SOURCE].count == 64u);
    assert(perf_source_frames == 64u && perf_changed_samples == 62u);
    for (uint32_t n = 0; n < 230u; ++n) {
        ++default_pixels[0];
        init_swap(swap, head, default_surface);
        WORD(display, SWAP_QUEUE) = (uintptr_t)swap;
        ahv_display_service_kick_body(display);
    }
    assert(perf_samples[PERF_TOTAL].count == 295u);
    assert(perf_reports == 4u && perf_samples[PERF_LOG].count == 4u);
    assert(reported_hz == 24000001u && header_count == 4u);
    /* A nested completion after this frame's begin must not wrap the gap. */
    uint32_t old_gaps = perf_samples[PERF_GAP].count;
    perf_previous_end = fake_counter + 5000000000ULL;
    init_swap(swap, head, default_surface);
    WORD(display, SWAP_QUEUE) = (uintptr_t)swap;
    ahv_display_service_kick_body(display);
    assert(perf_samples[PERF_GAP].count == old_gaps);
    assert(perf_interleaved_gaps == 1u);
    ahv_display_service_stop_body(display, NULL);
    assert(perf_reports == 4u && !perf_previous_valid);
    assert(completion_count == 296u && copy_count == 295u * 480u);
    puts("native_display_timing_test: PASS");
    return 0;
}
