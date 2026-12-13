/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_Z2_SPI_H
#define APPLEHV_PINEPHONE_Z2_SPI_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    AHV_Z2_RAW_BOOTLOAD,
    AHV_Z2_REGISTER_WRITE,
    AHV_Z2_EXECUTE
} AhvZ2PhaseEvent;

typedef struct {
    uintptr_t core_caller;
    uintptr_t text_begin;
    uintptr_t text_end;
    size_t raw_min;
    size_t raw_max;
} AhvZ2SpiTransport;

/* A new raw HBPP transfer resets the synthetic controller phase even after
 * an earlier successful boot; this can happen on a driver power cycle. */
uint32_t ahv_z2_spi_next_running(uint32_t running, AhvZ2PhaseEvent event);

/* Original, bounded response to the Z2 driver's first synchronous ACK poll.
 * Return 1 only when this exact transaction is recognized; leave rx intact
 * and return 0 for all other commands. Firmware payloads are never read. */
int ahv_z2_spi_first_ack(const uint8_t *tx, size_t tx_length,
                         uint8_t *rx, size_t rx_length, int running);

/* The original driver's ATN_ACK step uses the same command/reply pair as
 * the first poll, but transfers only two bytes. */
int ahv_z2_spi_short_ack(const uint8_t *tx, size_t tx_length,
                         uint8_t *rx, size_t rx_length, int running);

/* The pinned register-write helper sends a 16-byte HBPP control packet,
 * then expects 0x4ad1 from the following two-byte ATN_ACK. Unlike DATA,
 * this is a control buffer and contains no firmware. */
int ahv_z2_spi_register_write(const uint8_t *tx, size_t tx_length,
                              uint8_t *rx, size_t rx_length);
int ahv_z2_spi_register_write_ack(const uint8_t *tx, size_t tx_length,
                                  uint8_t *rx, size_t rx_length);

/* Pinned Z2 calibration request at c044deac. The original driver checks
 * transfer success, waits, then obtains an ATN_ACK separately. */
int ahv_z2_spi_calibration_request(const uint8_t *tx, size_t tx_length,
                                   uint8_t *rx, size_t rx_length);

/* The original Z2 bootloader sends a fixed 12-byte HBPP EXEC command from
 * c044e89c. Only the pinned call site may use this response. */
int ahv_z2_spi_execute_request(const uint8_t *tx, size_t tx_length,
                               uint8_t *rx, size_t rx_length);

/* The original driver issues its E2 device-info request twice from two
 * call sites. This reply advertises interface v1 and a 0x294-byte packet. */
int ahv_z2_spi_device_info(const uint8_t *tx, size_t tx_length,
                           uint8_t *rx, size_t rx_length);

/* Recognize the one pinned raw Z2 bootload transfer. This transport step
 * has no receive buffer or completion callback: success is the synchronous
 * IOReturn from transferData. Only metadata is inspected; `tx` is never
 * dereferenced, copied, logged, or retained. Unknown transfers return a
 * bounded error on this nub. HBPP packet checksums are a later protocol
 * step and are not represented in this raw transfer. */
int ahv_z2_spi_raw_bootload(const AhvZ2SpiTransport *binding,
                            uintptr_t immediate_caller,
                            uintptr_t upper_caller, uintptr_t tx,
                            uintptr_t rx, size_t length,
                            uintptr_t stack0, uintptr_t stack5);

/* The driver's subsequent 272-byte HBPP DATA submissions contain firmware.
 * Recognize transport metadata only; the caller discards the bytes. */
int ahv_z2_spi_data_packet(const AhvZ2SpiTransport *binding,
                           uintptr_t immediate_caller,
                           uintptr_t upper_caller, uintptr_t tx,
                           uintptr_t rx, size_t length);

/* Answer the pinned synchronous GET_REPORT_INFO exchange. Only the two
 * control bytes are inspected; unknown report IDs are rejected. */
int ahv_z2_spi_report_info(const uint8_t *tx, size_t tx_length,
                           uint8_t *rx, size_t rx_length,
                           uint8_t *report_id);

/* The pinned deviceGetReportShort calls at c044c848/c044c908 read the
 * e3-advertised short reports in two 16-byte stages. */
int ahv_z2_spi_report_short(const uint8_t *tx, size_t tx_length,
                            uint8_t *rx, size_t rx_length,
                            uint8_t *report_id, uint8_t *stage,
                            uint8_t family_id);

/* The original driver reads command status using E1 and performs a
 * boot-time MemRead using the fixed eight-byte 1C 73 packet.
 * Their payloads are status/zeroes; no firmware bytes are inspected. */
int ahv_z2_spi_command_status(const uint8_t *tx, size_t tx_length,
                              uint8_t *rx, size_t rx_length);
int ahv_z2_spi_memread(const uint8_t *tx, size_t tx_length,
                       uint8_t *rx, size_t rx_length);
int ahv_z2_spi_long_ack(const uint8_t *tx, size_t tx_length,
                        uint8_t *rx, size_t rx_length);
int ahv_z2_spi_short_control_write(const uint8_t *tx, size_t tx_length,
                                    uint8_t *rx, size_t rx_length,
                                    uint8_t *report_id);
int ahv_z2_spi_small_result_read(const uint8_t *tx, size_t tx_length,
                                  uint8_t *rx, size_t rx_length);

/* The original driver's 0xEA/0xEB length/data exchange carries one complete
 * 0x44 path payload. The request counter alternates between 1 and 2 after
 * successful frames. Return 0 for malformed requests or missing payload.
 * The caller keeps the payload stable until the data stage completes. */
int ahv_z2_spi_frame_length(const uint8_t *tx, size_t tx_length,
                            uint8_t *rx, size_t rx_length,
                            size_t payload_length);
int ahv_z2_spi_frame_data(const uint8_t *tx, size_t tx_length,
                          uint8_t *rx, size_t rx_length,
                          const uint8_t *payload, size_t payload_length);
#endif
