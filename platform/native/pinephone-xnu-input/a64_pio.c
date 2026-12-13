/* SPDX-License-Identifier: MIT */
#include "a64_pio.h"

enum {
    PH_CFG0 = 0x0fcu,
    PH_CFG1 = 0x100u,
    PH_DATA = 0x10cu,
    PH_CFG_GPIO_INPUT = 0u,
    PH_CFG_GPIO_OUTPUT = 1u,
    PH_INPUT_PIN = 4u,
    PH_RESET_PIN = 11u
};

static int valid_io(const AhvA64PioIo *io)
{
    return io && io->read32 && io->write32;
}

static AhvA64PioResult read_reg(const AhvA64PioIo *io, uint32_t offset,
                                uint32_t *value)
{
    return io->read32(io->context, AHV_A64_PIO_BASE + offset, value) == 0 ?
           AHV_A64_PIO_OK : AHV_A64_PIO_IO_ERROR;
}

static AhvA64PioResult write_field(const AhvA64PioIo *io, uint32_t offset,
                                  uint32_t mask, uint32_t field_value)
{
    uint32_t address = AHV_A64_PIO_BASE + offset;
    uint32_t prior;
    if (io->read32(io->context, address, &prior) != 0)
        return AHV_A64_PIO_IO_ERROR;
    uint32_t value = (prior & ~mask) | (field_value & mask);
    if (io->write32(io->context, address, value) != 0)
        return AHV_A64_PIO_IO_ERROR;
    uint32_t observed;
    if (io->read32(io->context, address, &observed) != 0)
        return AHV_A64_PIO_IO_ERROR;
    return (observed & mask) == (value & mask) ? AHV_A64_PIO_OK :
           AHV_A64_PIO_VERIFY_FAILED;
}

static AhvA64PioResult check_pin_mode(const AhvA64PioIo *io, uint32_t pin,
                                     uint32_t expected)
{
    uint32_t mode;
    uint32_t offset;
    uint32_t shift;
    if (pin == PH_INPUT_PIN) {
        offset = PH_CFG0;
        shift = 4u * PH_INPUT_PIN;
    } else if (pin == PH_RESET_PIN) {
        offset = PH_CFG1;
        shift = 4u * (PH_RESET_PIN - 8u);
    } else {
        return AHV_A64_PIO_UNSUPPORTED_PIN;
    }
    AhvA64PioResult result = read_reg(io, offset, &mode);
    if (result != AHV_A64_PIO_OK) return result;
    return ((mode >> shift) & 0xfu) == expected ? AHV_A64_PIO_OK :
           AHV_A64_PIO_WRONG_MODE;
}

AhvA64PioResult ahv_a64_pio_configure_ph_input(const AhvA64PioIo *io,
                                               uint32_t pin)
{
    if (!valid_io(io)) return AHV_A64_PIO_BAD_ARGUMENT;
    if (pin != PH_INPUT_PIN) return AHV_A64_PIO_UNSUPPORTED_PIN;
    const uint32_t shift = 4u * PH_INPUT_PIN;
    return write_field(io, PH_CFG0, 0xfu << shift,
                       PH_CFG_GPIO_INPUT << shift);
}

AhvA64PioResult ahv_a64_pio_read_ph_input(const AhvA64PioIo *io,
                                          uint32_t pin, uint8_t *high)
{
    if (!valid_io(io) || !high) return AHV_A64_PIO_BAD_ARGUMENT;
    if (pin != PH_INPUT_PIN) return AHV_A64_PIO_UNSUPPORTED_PIN;
    AhvA64PioResult result = check_pin_mode(io, pin, PH_CFG_GPIO_INPUT);
    if (result != AHV_A64_PIO_OK) return result;
    uint32_t value;
    result = read_reg(io, PH_DATA, &value);
    if (result != AHV_A64_PIO_OK) return result;
    *high = (uint8_t)((value >> PH_INPUT_PIN) & 1u);
    return AHV_A64_PIO_OK;
}

AhvA64PioResult ahv_a64_pio_configure_ph_reset_output(
    const AhvA64PioIo *io, uint32_t pin, uint8_t initial_high)
{
    if (!valid_io(io) || initial_high > 1u)
        return AHV_A64_PIO_BAD_ARGUMENT;
    if (pin != PH_RESET_PIN) return AHV_A64_PIO_UNSUPPORTED_PIN;
    uint32_t data_mask = 1u << PH_RESET_PIN;
    AhvA64PioResult result = write_field(
        io, PH_DATA, data_mask, (uint32_t)initial_high << PH_RESET_PIN);
    if (result != AHV_A64_PIO_OK) return result;
    const uint32_t shift = 4u * (PH_RESET_PIN - 8u);
    return write_field(io, PH_CFG1, 0xfu << shift,
                       PH_CFG_GPIO_OUTPUT << shift);
}

AhvA64PioResult ahv_a64_pio_write_ph_reset(const AhvA64PioIo *io,
                                            uint32_t pin, uint8_t high)
{
    if (!valid_io(io) || high > 1u) return AHV_A64_PIO_BAD_ARGUMENT;
    if (pin != PH_RESET_PIN) return AHV_A64_PIO_UNSUPPORTED_PIN;
    AhvA64PioResult result = check_pin_mode(io, pin, PH_CFG_GPIO_OUTPUT);
    if (result != AHV_A64_PIO_OK) return result;
    return write_field(io, PH_DATA, 1u << PH_RESET_PIN,
                       (uint32_t)high << PH_RESET_PIN);
}
