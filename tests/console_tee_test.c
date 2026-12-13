/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "../platform/native/pinephone-xnu-console/console.h"

typedef struct {
    char events[16];
    unsigned event_count;
    uint32_t unit;
    uint32_t line;
    uint32_t video_character;
    int serial_character;
} Mock;

static Mock mock;

static void
mock_video_putc(uint32_t unit, uint32_t line, uint32_t character)
{
    mock.events[mock.event_count++] = 'V';
    mock.unit = unit;
    mock.line = line;
    mock.video_character = character;
}

static void
mock_serial_putc(int character)
{
    mock.events[mock.event_count++] = 'S';
    mock.serial_character = character;
}

const AhvConsoleTeeBindings ahv_console_tee_bindings = {
    .video_putc = mock_video_putc,
    .serial_putc = mock_serial_putc,
};

static void
test_serial_then_video_and_byte_preservation(void)
{
    static const unsigned char characters[] = {0x00, 0x0d, 0x0a, 0xe7};
    static const char expected_order[] = "SVSVSVSV";

    for (unsigned i = 0; i < sizeof(characters); i++) {
        uint32_t unit = 0x10203040u + i;
        uint32_t line = 0x50607080u + i;
        ahv_console_tee_putc(unit, line, (char)characters[i]);
        assert(mock.unit == unit);
        assert(mock.line == line);
        assert(mock.serial_character == characters[i]);
        assert(mock.video_character == characters[i]);
    }
    assert(mock.event_count == sizeof(expected_order) - 1);
    for (unsigned i = 0; i < mock.event_count; i++) {
        assert(mock.events[i] == expected_order[i]);
    }
}

static void
test_null_bindings_and_individual_callbacks(void)
{
    const AhvConsoleTeeBindings none = {0};
    const AhvConsoleTeeBindings serial_only = {
        .serial_putc = mock_serial_putc,
    };
    const AhvConsoleTeeBindings video_only = {
        .video_putc = mock_video_putc,
    };
    unsigned before = mock.event_count;

    ahv_console_tee_dispatch(0, 1, 2, 'x');
    ahv_console_tee_dispatch(&none, 1, 2, 'x');
    assert(mock.event_count == before);

    ahv_console_tee_dispatch(&serial_only, 3, 4, (char)0xff);
    assert(mock.event_count == before + 1);
    assert(mock.events[before] == 'S');
    assert(mock.serial_character == 0xff);

    before = mock.event_count;
    ahv_console_tee_dispatch(&video_only, 5, 6, (char)0xff);
    assert(mock.event_count == before + 1);
    assert(mock.events[before] == 'V');
    assert(mock.unit == 5 && mock.line == 6);
    assert(mock.video_character == 0xffu);
}

int
main(void)
{
    test_serial_then_video_and_byte_preservation();
    test_null_bindings_and_individual_callbacks();
    puts("console tee contracts passed");
    return 0;
}
