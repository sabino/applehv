/* SPDX-License-Identifier: MIT */
#include "z2_spi.h"

uint32_t ahv_z2_spi_next_running(uint32_t running, AhvZ2PhaseEvent event)
{
    if (event == AHV_Z2_RAW_BOOTLOAD) return 0;
    if (event == AHV_Z2_REGISTER_WRITE || event == AHV_Z2_EXECUTE) return 1;
    return running;
}

int ahv_z2_spi_first_ack(const uint8_t *tx, size_t tx_length,
                         uint8_t *rx, size_t rx_length, int running)
{
    if (!tx || !rx || tx_length != 16 || rx_length != 16 ||
        tx[0] != 0x1a || tx[1] != 0xa1) {
        return 0;
    }
    for (size_t i = 2; i < 16; i += 2) {
        if (tx[i] != 0x18 || tx[i + 1] != 0xe1) {
            return 0;
        }
    }
    rx[0] = running ? 0x4a : 0x4b;
    rx[1] = running ? 0xd1 : 0xc1;
    for (size_t i = 2; i < 16; i += 2) {
        rx[i] = 0x18;
        rx[i + 1] = 0xe1;
    }
    return 1;
}

int ahv_z2_spi_short_ack(const uint8_t *tx, size_t tx_length,
                         uint8_t *rx, size_t rx_length, int running)
{
    if (!tx || !rx || tx_length != 2 || rx_length != 2 ||
        tx[0] != 0x1a || tx[1] != 0xa1) {
        return 0;
    }
    rx[0] = running ? 0x4a : 0x4b;
    rx[1] = running ? 0xd1 : 0xc1;
    return 1;
}

int ahv_z2_spi_register_write(const uint8_t *tx, size_t tx_length,
                              uint8_t *rx, size_t rx_length)
{
    if (!tx || !rx || tx_length != 16u || rx_length != 16u ||
        tx[0] != 0x1eu || tx[1] != 0x33u) {
        return 0;
    }
    for (size_t i = 0; i < 16u; ++i) {
        rx[i] = 0;
    }
    return 1;
}

int ahv_z2_spi_register_write_ack(const uint8_t *tx, size_t tx_length,
                                  uint8_t *rx, size_t rx_length)
{
    if (!tx || !rx || tx_length != 2u || rx_length != 2u ||
        tx[0] != 0x1au || tx[1] != 0xa1u) {
        return 0;
    }
    rx[0] = 0x4au;
    rx[1] = 0xd1u;
    return 1;
}

int ahv_z2_spi_calibration_request(const uint8_t *tx, size_t tx_length,
                                   uint8_t *rx, size_t rx_length)
{
    if (!tx || !rx || tx_length != 2u || rx_length != 2u ||
        tx[0] != 0x1fu || tx[1] != 0x01u) {
        return 0;
    }
    rx[0] = 0;
    rx[1] = 0;
    return 1;
}

int ahv_z2_spi_execute_request(const uint8_t *tx, size_t tx_length,
                               uint8_t *rx, size_t rx_length)
{
    if (!tx || !rx || tx_length != 12u || rx_length != 12u ||
        tx[0] != 0x1du || tx[1] != 0x53u) {
        return 0;
    }
    for (size_t i = 0; i < 12u; ++i) {
        rx[i] = 0;
    }
    return 1;
}

int ahv_z2_spi_device_info(const uint8_t *tx, size_t tx_length,
                           uint8_t *rx, size_t rx_length)
{
    if (!tx || !rx || tx_length != 16u || rx_length != 16u ||
        tx[0] != 0xe2u) {
        return 0;
    }
    uint16_t request_sum = 0;
    for (size_t i = 0; i < 14u; ++i) {
        request_sum += tx[i];
    }
    if (tx[14] != (uint8_t)request_sum ||
        tx[15] != (uint8_t)(request_sum >> 8)) {
        return 0;
    }
    for (size_t i = 0; i < 16u; ++i) {
        rx[i] = 0;
    }
    rx[0] = 0xe2u;
    rx[2] = 1u;
    rx[3] = 0x94u;
    rx[4] = 0x02u;
    uint16_t response_sum = 0;
    for (size_t i = 0; i < 14u; ++i) {
        response_sum += rx[i];
    }
    rx[14] = (uint8_t)response_sum;
    rx[15] = (uint8_t)(response_sum >> 8);
    return 1;
}

int ahv_z2_spi_raw_bootload(const AhvZ2SpiTransport *binding,
                            uintptr_t immediate_caller,
                            uintptr_t upper_caller, uintptr_t tx,
                            uintptr_t rx, size_t length,
                            uintptr_t stack0, uintptr_t stack5)
{
    /* The native adapter first checks the exact per-kernel call-site guard.
     * Only metadata is accepted here. The transmit argument is an
     * allocated IOBufferMemoryDescriptor, not a fixed-address buffer: the
     * original loader creates it for each download. Check kernel pointer
     * shape without reading the descriptor or any firmware payload byte. */
    return binding && immediate_caller == binding->core_caller &&
           upper_caller >= binding->text_begin &&
           upper_caller < binding->text_end &&
           tx >= 0xc0000000u && tx < 0xf0000000u && !(tx & 3u) && rx == 0u &&
           length >= binding->raw_min && length <= binding->raw_max &&
           !(length & 3u) && stack0 == 0u && stack5 == 0u;
}

int ahv_z2_spi_data_packet(const AhvZ2SpiTransport *binding,
                           uintptr_t immediate_caller,
                           uintptr_t upper_caller, uintptr_t tx,
                           uintptr_t rx, size_t length)
{
    return binding && immediate_caller == binding->core_caller &&
           upper_caller >= binding->text_begin &&
           upper_caller < binding->text_end &&
           tx != 0u && rx == 0u && length == 272u;
}

int ahv_z2_spi_report_info(const uint8_t *tx, size_t tx_length,
                           uint8_t *rx, size_t rx_length,
                           uint8_t *report_id)
{
    if (!tx || !rx || !report_id || tx_length != 16u ||
        rx_length != 16u || tx[0] != 0xe3u) {
        return 0;
    }
    uint8_t id = tx[1];
    uint16_t length;
    switch (id) {
    case 0x70: /* one-byte probe report */
    case 0xbf: /* observed user-client probe; conservative zero byte */
    case 0xd0: /* sensor-region descriptor */
    case 0xd1: /* family ID */
    case 0xa1: /* sensor-region parameters */
        length = 1u;
        break;
    case 0xd3: /* sensor information */
        length = 5u;
        break;
    case 0xd9: /* surface dimensions */
        length = 8u;
        break;
    default:
        return 0;
    }
    uint16_t request_sum = 0;
    for (size_t i = 0; i < 14u; ++i) {
        request_sum += tx[i];
    }
    if (tx[14] != (uint8_t)request_sum ||
        tx[15] != (uint8_t)(request_sum >> 8)) {
        return 0;
    }
    for (size_t i = 0; i < 16u; ++i) {
        rx[i] = 0;
    }
    rx[0] = 0xe3u;
    rx[3] = (uint8_t)length;
    rx[4] = (uint8_t)(length >> 8);
    uint16_t response_sum = 0;
    for (size_t i = 0; i < 14u; ++i) {
        response_sum += rx[i];
    }
    rx[14] = (uint8_t)response_sum;
    rx[15] = (uint8_t)(response_sum >> 8);
    *report_id = id;
    return 1;
}

static uint8_t report_length(uint8_t id)
{
    switch (id) {
    case 0x70u: case 0xbfu: case 0xd0u: case 0xd1u:
    case 0xa1u: return 1u;
    case 0xd3u: return 5u;
    case 0xd9u: return 8u;
    default: return 0u;
    }
}

static void finish_sum(uint8_t *rx)
{
    uint16_t sum = 0;
    for (size_t i = 0; i < 14u; ++i) sum += rx[i];
    rx[14] = (uint8_t)sum;
    rx[15] = (uint8_t)(sum >> 8);
}

int ahv_z2_spi_report_short(const uint8_t *tx, size_t tx_length,
                            uint8_t *rx, size_t rx_length,
                            uint8_t *report_id, uint8_t *stage,
                            uint8_t family_id)
{
    if (!tx || !rx || !report_id || !stage || tx_length != 16u ||
        rx_length != 16u || !family_id || tx[0] != 0xe6u || tx[2] > 1u ||
        report_length(tx[1]) == 0u || tx[3] != report_length(tx[1]) ||
        tx[4] != 0u) {
        return 0;
    }
    uint16_t request_sum = 0;
    for (size_t i = 0; i < 14u; ++i) {
        request_sum += tx[i];
    }
    /* deviceGetReportShort changes byte 2 from 0 to 1 for its second
     * transfer but does not refresh the request checksum. */
    request_sum -= tx[2];
    if (tx[14] != (uint8_t)request_sum ||
        tx[15] != (uint8_t)(request_sum >> 8)) {
        return 0;
    }
    for (size_t i = 0; i < 16u; ++i) {
        rx[i] = 0;
    }
    rx[0] = 0xe6u;
    rx[2] = tx[2];
    if (tx[2] == 1u) {
        switch (tx[1]) {
        case 0xd1u: rx[3] = family_id; break;
        case 0xd3u:
            rx[3] = 1u; /* little-endian */
            rx[4] = 15u; /* rows */
            rx[5] = 10u; /* columns */
            rx[6] = 51u; /* BCD version low byte */
            break;
        case 0xd9u:
            /* 5000 x 7500 surface units, little-endian u32. */
            rx[3] = 0x88u; rx[4] = 0x13u;
            rx[7] = 0x4cu; rx[8] = 0x1du;
            break;
        default: /* region/parameter/probe report: zero */ break;
        }
    }
    finish_sum(rx);
    *report_id = tx[1];
    *stage = tx[2];
    return 1;
}

int ahv_z2_spi_command_status(const uint8_t *tx, size_t tx_length,
                              uint8_t *rx, size_t rx_length)
{
    if (!tx || !rx || tx_length != 16u || rx_length != 16u ||
        tx[0] != 0xe1u || tx[14] != 0xe1u || tx[15] != 0u) {
        return 0;
    }
    for (size_t i = 0; i < 16u; ++i) rx[i] = 0u;
    rx[0] = 0xe1u;
    finish_sum(rx);
    return 1;
}

int ahv_z2_spi_memread(const uint8_t *tx, size_t tx_length,
                       uint8_t *rx, size_t rx_length)
{
    if (!tx || !rx || tx_length != 8u || rx_length != 8u ||
        tx[0] != 0x1cu || tx[1] != 0x73u) return 0;
    uint16_t sum = 0;
    for (size_t i = 2u; i < 6u; ++i) sum += tx[i];
    if (tx[6] != (uint8_t)(sum >> 8) || tx[7] != (uint8_t)sum) return 0;
    for (size_t i = 0; i < 8u; ++i) rx[i] = 0u;
    return 1;
}

int ahv_z2_spi_long_ack(const uint8_t *tx, size_t tx_length,
                        uint8_t *rx, size_t rx_length)
{
    if (!tx || !rx || tx_length != 8u || rx_length != 8u ||
        tx[0] != 0x1au || tx[1] != 0xa1u) return 0;
    for (size_t i = 2u; i < 8u; i += 2u) {
        if (tx[i] != 0x18u || tx[i + 1u] != 0xe1u) return 0;
    }
    rx[0] = 0x4au; rx[1] = 0xd1u;
    for (size_t i = 2u; i < 8u; ++i) rx[i] = 0u;
    return 1;
}

int ahv_z2_spi_short_control_write(const uint8_t *tx, size_t tx_length,
                                    uint8_t *rx, size_t rx_length,
                                    uint8_t *report_id)
{
    if (!tx || !rx || !report_id || tx_length != 16u ||
        rx_length != 16u || tx[0] != 0xe4u || tx[2] > 11u) return 0;
    uint16_t sum = 0;
    for (size_t i = 0; i < 14u; ++i) sum += tx[i];
    if (tx[14] != (uint8_t)sum || tx[15] != (uint8_t)(sum >> 8))
        return 0;
    for (size_t i = 0; i < 16u; ++i) rx[i] = 0u;
    rx[0] = 0xe4u;
    finish_sum(rx);
    *report_id = tx[1];
    return 1;
}

int ahv_z2_spi_small_result_read(const uint8_t *tx, size_t tx_length,
                                  uint8_t *rx, size_t rx_length)
{
    /* Ghidra: c044513c checks the transfer status but does not inspect
     * either returned byte. This caller and nub are pinned in the wrapper. */
    if (!tx || !rx || tx_length != 2u || rx_length != 2u) return 0;
    rx[0] = 0u;
    rx[1] = 0u;
    return 1;
}

int ahv_z2_spi_frame_length(const uint8_t *tx, size_t tx_length,
                            uint8_t *rx, size_t rx_length,
                            size_t payload_length)
{
    if (!tx || !rx || tx_length != 16u || rx_length != 16u ||
        (tx[0] != 0xeau && tx[0] != 0xebu) ||
        (tx[1] != 1u && tx[1] != 2u) || tx[2] != 0u ||
        !payload_length || payload_length > 500u) return 0;
    uint16_t request_sum = 0;
    for (size_t i = 0; i < 14u; ++i) request_sum += tx[i];
    if (tx[14] != (uint8_t)request_sum ||
        tx[15] != (uint8_t)(request_sum >> 8)) return 0;
    for (size_t i = 0; i < 16u; ++i) rx[i] = 0;
    uint16_t length = (uint16_t)(payload_length + 2u);
    rx[0] = tx[0];
    rx[1] = (uint8_t)length;
    rx[2] = (uint8_t)(length >> 8);
    finish_sum(rx);
    return 1;
}

int ahv_z2_spi_frame_data(const uint8_t *tx, size_t tx_length,
                          uint8_t *rx, size_t rx_length,
                          const uint8_t *payload, size_t payload_length)
{
    if (!tx || !rx || !payload || !payload_length ||
        payload_length > 500u ||
        tx_length != payload_length + 7u || rx_length != tx_length ||
        (tx[0] != 0xeau && tx[0] != 0xebu) ||
        (tx[1] != 1u && tx[1] != 2u) || tx[2] != 1u) return 0;
    uint16_t request_sum = 0;
    for (size_t i = 0; i < 14u; ++i) request_sum += tx[i];
    if (tx[tx_length - 2u] != (uint8_t)request_sum ||
        tx[tx_length - 1u] != (uint8_t)(request_sum >> 8)) return 0;
    for (size_t i = 0; i < rx_length; ++i) rx[i] = 0;
    uint16_t length = (uint16_t)(payload_length + 2u);
    rx[0] = tx[0];
    rx[2] = (uint8_t)length;
    rx[3] = (uint8_t)(length >> 8);
    rx[4] = (uint8_t)(0u - (uint8_t)(rx[0] + rx[2] + rx[3]));
    uint16_t payload_sum = 0;
    for (size_t i = 0; i < payload_length; ++i) {
        rx[5u + i] = payload[i];
        payload_sum += payload[i];
    }
    /* A frame body can make this checksum start at an odd address.  XNU
     * enables ARM alignment faults, so keep these as explicit byte stores;
     * otherwise clang may combine them into an unaligned STRH. */
    volatile uint8_t *checksum = rx + rx_length - 2u;
    checksum[0] = (uint8_t)payload_sum;
    checksum[1] = (uint8_t)(payload_sum >> 8);
    return 1;
}
