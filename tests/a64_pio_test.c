/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "a64_pio.h"

enum { REG_COUNT = 3, LOG_COUNT = 8 };
typedef struct { uint32_t address, value; } Register;
typedef struct {
    Register regs[REG_COUNT];
    Register log[LOG_COUNT];
    unsigned reads, writes, log_count;
    unsigned fail_read_at;
    int fail_write;
    uint32_t ignore_write_address;
} Fake;

static Register *reg_for(Fake *fake, uint32_t address)
{
    for (unsigned i = 0; i < REG_COUNT; i++)
        if (fake->regs[i].address == address) return &fake->regs[i];
    assert(!"unexpected PIO register address");
    return NULL;
}

static int read32(void *context, uint32_t address, uint32_t *value)
{
    Fake *fake = context;
    fake->reads++;
    if (fake->fail_read_at == fake->reads) return -1;
    *value = reg_for(fake, address)->value;
    return 0;
}

static int write32(void *context, uint32_t address, uint32_t value)
{
    Fake *fake = context;
    assert(fake->log_count < LOG_COUNT);
    fake->log[fake->log_count++] = (Register){address, value};
    fake->writes++;
    if (fake->fail_write) return -1;
    if (address != fake->ignore_write_address)
        reg_for(fake, address)->value = value;
    return 0;
}

static AhvA64PioIo io_for(Fake *fake)
{
    return (AhvA64PioIo){fake, read32, write32};
}

static Fake fake_with_defaults(void)
{
    Fake fake = {0};
    fake.regs[0] = (Register){AHV_A64_PIO_BASE + 0xfc, 0xa5a5a5a5u};
    fake.regs[1] = (Register){AHV_A64_PIO_BASE + 0x100, 0x5a5a5a5au};
    fake.regs[2] = (Register){AHV_A64_PIO_BASE + 0x10c, 0xdeadbeefu};
    return fake;
}

static void test_ph4_input_rmw_and_read(void)
{
    Fake fake = fake_with_defaults();
    AhvA64PioIo io = io_for(&fake);
    const uint32_t before = fake.regs[0].value;
    const uint32_t mask = 0xfu << 16;
    assert(ahv_a64_pio_configure_ph_input(&io, 4) == AHV_A64_PIO_OK);
    assert(fake.regs[0].value == (before & ~mask));
    assert(fake.writes == 1 && fake.log[0].address == AHV_A64_PIO_BASE + 0xfc);
    uint8_t high = 0xff;
    assert(ahv_a64_pio_read_ph_input(&io, 4, &high) == AHV_A64_PIO_OK);
    assert(high == 0u); /* The seeded data register has PH4 low. */
    fake.regs[2].value |= 1u << 4;
    assert(ahv_a64_pio_read_ph_input(&io, 4, &high) == AHV_A64_PIO_OK);
    assert(high == 1u);
}

static void test_reset_latch_precedes_output_mux_and_preserves_fields(void)
{
    Fake fake = fake_with_defaults();
    AhvA64PioIo io = io_for(&fake);
    const uint32_t data_before = fake.regs[2].value;
    const uint32_t cfg_before = fake.regs[1].value;
    const uint32_t data_mask = 1u << 11;
    const uint32_t cfg_mask = 0xfu << 12;
    assert(ahv_a64_pio_configure_ph_reset_output(&io, 11, 1) ==
           AHV_A64_PIO_OK);
    assert(fake.log_count == 2);
    assert(fake.log[0].address == AHV_A64_PIO_BASE + 0x10c);
    assert(fake.log[1].address == AHV_A64_PIO_BASE + 0x100);
    assert(fake.regs[2].value == (data_before | data_mask));
    assert(fake.regs[1].value == ((cfg_before & ~cfg_mask) | (1u << 12)));
    assert(ahv_a64_pio_write_ph_reset(&io, 11, 0) == AHV_A64_PIO_OK);
    assert(fake.regs[2].value == (data_before & ~data_mask));
    assert((fake.regs[1].value & ~cfg_mask) == (cfg_before & ~cfg_mask));
}

static void test_rejects_other_pins_before_io(void)
{
    Fake fake = fake_with_defaults();
    AhvA64PioIo io = io_for(&fake);
    uint8_t high = 0;
    assert(ahv_a64_pio_configure_ph_input(&io, 3) ==
           AHV_A64_PIO_UNSUPPORTED_PIN);
    assert(ahv_a64_pio_read_ph_input(&io, 11, &high) ==
           AHV_A64_PIO_UNSUPPORTED_PIN);
    assert(ahv_a64_pio_configure_ph_reset_output(&io, 4, 0) ==
           AHV_A64_PIO_UNSUPPORTED_PIN);
    assert(ahv_a64_pio_write_ph_reset(&io, 12, 1) ==
           AHV_A64_PIO_UNSUPPORTED_PIN);
    assert(fake.reads == 0 && fake.writes == 0);
}

static void test_mode_and_argument_gates(void)
{
    Fake fake = fake_with_defaults();
    AhvA64PioIo io = io_for(&fake);
    uint8_t high = 0x7f;
    assert(ahv_a64_pio_read_ph_input(&io, 4, &high) ==
           AHV_A64_PIO_WRONG_MODE);
    assert(high == 0x7f);
    assert(ahv_a64_pio_write_ph_reset(&io, 11, 1) ==
           AHV_A64_PIO_WRONG_MODE);
    assert(ahv_a64_pio_configure_ph_reset_output(&io, 11, 2) ==
           AHV_A64_PIO_BAD_ARGUMENT);
    assert(ahv_a64_pio_write_ph_reset(&io, 11, 2) ==
           AHV_A64_PIO_BAD_ARGUMENT);
    assert(ahv_a64_pio_read_ph_input(&io, 4, NULL) ==
           AHV_A64_PIO_BAD_ARGUMENT);
    assert(ahv_a64_pio_configure_ph_input(NULL, 4) ==
           AHV_A64_PIO_BAD_ARGUMENT);
}

static void test_mmio_errors_and_readback(void)
{
    Fake fake = fake_with_defaults();
    AhvA64PioIo io = io_for(&fake);
    fake.fail_read_at = 1;
    assert(ahv_a64_pio_configure_ph_input(&io, 4) == AHV_A64_PIO_IO_ERROR);
    assert(fake.writes == 0);

    fake = fake_with_defaults();
    io = io_for(&fake);
    fake.fail_write = 1;
    assert(ahv_a64_pio_configure_ph_input(&io, 4) == AHV_A64_PIO_IO_ERROR);
    assert(fake.writes == 1);

    fake = fake_with_defaults();
    io = io_for(&fake);
    fake.ignore_write_address = AHV_A64_PIO_BASE + 0xfc;
    assert(ahv_a64_pio_configure_ph_input(&io, 4) ==
           AHV_A64_PIO_VERIFY_FAILED);
}

int main(void)
{
    test_ph4_input_rmw_and_read();
    test_reset_latch_precedes_output_mux_and_preserves_fields();
    test_rejects_other_pins_before_io();
    test_mode_and_argument_gates();
    test_mmio_errors_and_readback();
    puts("A64 PinePhone PIO: PASS");
    return 0;
}
