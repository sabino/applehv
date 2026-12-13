/* SPDX-License-Identifier: MIT */
#include "z2_spi.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

int main(void)
{
    const AhvZ2SpiTransport binding = {0xc015b93bu, 0xc0440000u, 0xc0458000u, 0xbfe8u, 0xbfe8u};
    const uint8_t ack_poll[16] = {
        0x1a, 0xa1, 0x18, 0xe1, 0x18, 0xe1, 0x18, 0xe1,
        0x18, 0xe1, 0x18, 0xe1, 0x18, 0xe1, 0x18, 0xe1
    };
    const uint8_t expected[16] = {
        0x4b, 0xc1, 0x18, 0xe1, 0x18, 0xe1, 0x18, 0xe1,
        0x18, 0xe1, 0x18, 0xe1, 0x18, 0xe1, 0x18, 0xe1
    };
    uint32_t running = 0;
    running = ahv_z2_spi_next_running(running, AHV_Z2_RAW_BOOTLOAD);
    assert(running == 0);
    running = ahv_z2_spi_next_running(running, AHV_Z2_REGISTER_WRITE);
    assert(running == 1);
    running = ahv_z2_spi_next_running(running, AHV_Z2_EXECUTE);
    assert(running == 1);
    running = ahv_z2_spi_next_running(running, AHV_Z2_RAW_BOOTLOAD);
    assert(running == 0);
    uint8_t rx[16], wrong[16];
    memset(rx, 0x5a, sizeof(rx));
    assert(ahv_z2_spi_short_ack(ack_poll, 2, rx, 2, running));
    assert(rx[0] == 0x4b && rx[1] == 0xc1);
    memset(rx, 0x5a, sizeof(rx));
    assert(ahv_z2_spi_first_ack(ack_poll, sizeof(ack_poll), rx,
                                sizeof(rx), 0) == 1);
    assert(memcmp(rx, expected, sizeof(rx)) == 0);
    memcpy(wrong, ack_poll, sizeof(wrong));
    wrong[3] = 0;
    memset(rx, 0x5a, sizeof(rx));
    assert(ahv_z2_spi_first_ack(wrong, sizeof(wrong), rx,
                                sizeof(rx), 0) == 0);
    for (size_t i = 0; i < sizeof(rx); ++i) assert(rx[i] == 0x5a);
    assert(ahv_z2_spi_first_ack(ack_poll, 15, rx, sizeof(rx), 0) == 0);
    assert(ahv_z2_spi_first_ack(ack_poll, sizeof(ack_poll), rx, 15, 0) == 0);
    memset(rx, 0x5a, sizeof(rx));
    assert(ahv_z2_spi_short_ack(ack_poll, 2, rx, 2, 0) == 1);
    assert(rx[0] == 0x4b && rx[1] == 0xc1 && rx[2] == 0x5a);
    memset(rx, 0x5a, sizeof(rx));
    assert(ahv_z2_spi_short_ack(ack_poll, 16, rx, 2, 0) == 0);
    assert(ahv_z2_spi_short_ack(ack_poll, 2, rx, 16, 0) == 0);
    assert(rx[0] == 0x5a);
    assert(ahv_z2_spi_first_ack(ack_poll, sizeof(ack_poll), rx,
                                sizeof(rx), 1) == 1);
    assert(rx[0] == 0x4a && rx[1] == 0xd1);
    assert(ahv_z2_spi_short_ack(ack_poll, 2, rx, 2, 1) == 1);
    assert(rx[0] == 0x4a && rx[1] == 0xd1);
    uint8_t write[16] = {0x1e, 0x33};
    memset(rx, 0x5a, sizeof(rx));
    assert(ahv_z2_spi_register_write(write, sizeof(write), rx, sizeof(rx)));
    for (size_t i = 0; i < sizeof(rx); ++i) assert(rx[i] == 0);
    write[1] ^= 1;
    memset(rx, 0x5a, sizeof(rx));
    assert(!ahv_z2_spi_register_write(write, sizeof(write), rx, sizeof(rx)));
    assert(rx[0] == 0x5a);
    assert(!ahv_z2_spi_register_write(write, 15, rx, sizeof(rx)));
    memset(rx, 0x5a, sizeof(rx));
    assert(ahv_z2_spi_register_write_ack(ack_poll, 2, rx, 2));
    assert(rx[0] == 0x4a && rx[1] == 0xd1 && rx[2] == 0x5a);
    assert(!ahv_z2_spi_register_write_ack(ack_poll, 16, rx, 2));
    uint8_t calibration[2] = {0x1f, 0x01};
    memset(rx, 0x5a, sizeof(rx));
    assert(ahv_z2_spi_calibration_request(calibration, 2, rx, 2));
    assert(rx[0] == 0 && rx[1] == 0 && rx[2] == 0x5a);
    calibration[1] = 0;
    memset(rx, 0x5a, sizeof(rx));
    assert(!ahv_z2_spi_calibration_request(calibration, 2, rx, 2));
    assert(rx[0] == 0x5a);
    uint8_t execute[12] = {0x1d, 0x53};
    memset(rx, 0x5a, sizeof(rx));
    assert(ahv_z2_spi_execute_request(execute, sizeof(execute), rx, 12));
    for (size_t i = 0; i < 12; ++i) assert(rx[i] == 0);
    assert(rx[12] == 0x5a);
    execute[1] = 0;
    memset(rx, 0x5a, sizeof(rx));
    assert(!ahv_z2_spi_execute_request(execute, sizeof(execute), rx, 12));
    assert(rx[0] == 0x5a);
    uint8_t device_info[16] = {0xe2};
    device_info[14] = 0xe2;
    memset(rx, 0x5a, sizeof(rx));
    assert(ahv_z2_spi_device_info(device_info, sizeof(device_info), rx,
                                  sizeof(rx)));
    assert(rx[0] == 0xe2 && rx[2] == 1 && rx[3] == 0x94 && rx[4] == 0x02);
    uint16_t info_sum = 0;
    for (size_t i = 0; i < 14; ++i) info_sum += rx[i];
    assert(rx[14] == (uint8_t)info_sum &&
           rx[15] == (uint8_t)(info_sum >> 8));
    device_info[14] ^= 1;
    memset(rx, 0x5a, sizeof(rx));
    assert(!ahv_z2_spi_device_info(device_info, sizeof(device_info), rx,
                                   sizeof(rx)));
    assert(rx[0] == 0x5a);
    /* The raw transfer gate checks only metadata. These are integer
     * addresses, never dereferenced as test or firmware bytes. */
    assert(ahv_z2_spi_raw_bootload(&binding, 0xc015b93bu, 0xc044b123u,
                                    0xc057d980u, 0u, 0xbfe8u, 0u, 0u));
    /* Battery publication changes heap layout. The descriptor in run 13
     * moved without changing the original transfer ABI or packet length. */
    assert(ahv_z2_spi_raw_bootload(&binding, 0xc015b93bu, 0xc044b123u,
                                    0xc057c800u, 0u, 0xbfe8u, 0u, 0u));
    assert(!ahv_z2_spi_raw_bootload(&binding, 0xc015b93bu, 0xc044b123u,
                                     0u, 0u, 0xbfe8u, 0u, 0u));
    assert(!ahv_z2_spi_raw_bootload(&binding, 0xc015b93bu, 0xc044b123u,
                                     0x12345678u, 0u, 0xbfe8u, 0u, 0u));
    assert(!ahv_z2_spi_raw_bootload(&binding, 0xc015b93bu, 0xc044b123u,
                                     0xc057c801u, 0u, 0xbfe8u, 0u, 0u));
    assert(!ahv_z2_spi_raw_bootload(&binding, 0xc015b93bu, 0xc044b123u,
                                     0xf057c800u, 0u, 0xbfe8u, 0u, 0u));
    assert(!ahv_z2_spi_raw_bootload(&binding, 0xc015b93bu, 0xc044b123u,
                                    0xc057d981u, 0u, 0xbfe8u, 0u, 0u));
    assert(!ahv_z2_spi_raw_bootload(&binding, 0xc015b93bu, 0xc044b123u,
                                    0xc057d980u, 0u, 0xbfe7u, 0u, 0u));
    assert(!ahv_z2_spi_raw_bootload(&binding, 0xc015b93bu, 0xc044b123u,
                                    0xc057d980u, 0u, 0xbfe8u, 0u, 1u));
    assert(!ahv_z2_spi_raw_bootload(&binding, 0xc015b93bu, 0xc0460000u,
                                    0xc057d980u, 0u, 0xbfe8u, 0u, 0u));
    assert(ahv_z2_spi_data_packet(&binding, 0xc015b93bu, 0xc044e038u,
                                  0x12345678u, 0u, 272u));
    assert(!ahv_z2_spi_data_packet(&binding, 0xc015b93bu, 0xc044e038u,
                                   0x12345678u, 0u, 271u));
    assert(!ahv_z2_spi_data_packet(&binding, 0xc015b93bu, 0xc0460000u,
                                   0x12345678u, 0u, 272u));
    assert(!ahv_z2_spi_data_packet(&binding, 0xc015b93bu, 0xc044e038u,
                                   0x12345678u, 0x87654321u, 272u));
    const AhvZ2SpiTransport newer = {
        0xc031becfu, 0xc0438000u, 0xc0446400u, 16u, 65536u
    };
    /* 7E18's preconstructed loader passed 54,156 bytes in the native run.
     * The same metadata helper accepts its bounded descriptor without
     * reading the deliberately unmapped synthetic pointer below. */
    assert(ahv_z2_spi_raw_bootload(&newer, 0xc031becfu, 0xc04451f0u,
                                  0xc057c800u, 0, 54156u, 0, 0));
    assert(ahv_z2_spi_raw_bootload(&newer, 0xc031becfu, 0xc04451f0u,
                                  0xc057c800u, 0, 65536u, 0, 0));
    assert(!ahv_z2_spi_raw_bootload(&newer, 0xc031becfu, 0xc04451f0u,
                                   0xc057c800u, 0, 65540u, 0, 0));
    assert(!ahv_z2_spi_raw_bootload(&newer, 0xc031becfu, 0xc04451f0u,
                                   0xc057c800u, 0, 15u, 0, 0));
    assert(!ahv_z2_spi_raw_bootload(&newer, 0xc015b93bu, 0xc04451f0u,
                                   0xc057c800u, 0, 54156u, 0, 0));
    assert(!ahv_z2_spi_raw_bootload(NULL, 0xc031becfu, 0xc04451f0u,
                                   0xc057c800u, 0, 54156u, 0, 0));
    for (size_t n = 0; n < 7; ++n) {
        const uint8_t ids[] = {0x70, 0xbf, 0xd0, 0xd1, 0xa1, 0xd3, 0xd9};
        const uint8_t sizes[] = {1, 1, 1, 1, 1, 5, 8};
        uint8_t request[16] = {0xe3, ids[n]};
        uint16_t sum = (uint16_t)(request[0] + request[1]);
        request[14] = (uint8_t)sum;
        request[15] = (uint8_t)(sum >> 8);
        uint8_t id = 0;
        memset(rx, 0x5a, sizeof(rx));
        assert(ahv_z2_spi_report_info(request, sizeof(request), rx,
                                      sizeof(rx), &id));
        assert(id == ids[n] && rx[0] == 0xe3 && rx[2] == 0 &&
               rx[3] == sizes[n] && rx[4] == 0);
        sum = 0;
        for (size_t i = 0; i < 14; ++i) sum += rx[i];
        assert(rx[14] == (uint8_t)sum && rx[15] == (uint8_t)(sum >> 8));
        request[14] ^= 1;
        memset(rx, 0x5a, sizeof(rx));
        assert(!ahv_z2_spi_report_info(request, sizeof(request), rx,
                                       sizeof(rx), &id));
        assert(rx[0] == 0x5a);
    }
    const uint8_t short_ids[] = {0x70, 0xbf, 0xd0, 0xd1, 0xa1, 0xd3, 0xd9};
    const uint8_t short_lengths[] = {1, 1, 1, 1, 1, 5, 8};
    for (size_t n = 0; n < sizeof(short_ids); ++n) {
      for (uint8_t phase = 0; phase <= 1; ++phase) {
        uint8_t request[16] = {0xe6, short_ids[n], phase, short_lengths[n]};
        uint16_t sum = 0;
        for (size_t i = 0; i < 14; ++i) sum += request[i];
        sum -= phase; /* The original driver does not refresh stage 1. */
        request[14] = (uint8_t)sum;
        request[15] = (uint8_t)(sum >> 8);
        uint8_t stage = 0xff, id = 0;
        memset(rx, 0x5a, sizeof(rx));
        assert(ahv_z2_spi_report_short(request, sizeof(request),
                                        rx, sizeof(rx), &id, &stage, 81u));
        assert(id == short_ids[n] && stage == phase &&
               rx[0] == 0xe6 && rx[2] == phase);
        if (phase == 1) {
            const uint8_t sensor[] = {1, 15, 10, 51, 0};
            const uint8_t surface[] = {0x88, 0x13, 0, 0, 0x4c, 0x1d, 0, 0};
            if (id == 0xd1) assert(rx[3] == 81);
            if (id == 0xd3) assert(memcmp(rx + 3, sensor, 5) == 0);
            if (id == 0xd9) assert(memcmp(rx + 3, surface, 8) == 0);
            if (id == 0xd0 || id == 0xa1 || id == 0x70 || id == 0xbf)
                assert(rx[3] == 0);
        }
        sum = 0;
        for (size_t i = 0; i < 14; ++i) sum += rx[i];
        assert(rx[14] == (uint8_t)sum && rx[15] == (uint8_t)(sum >> 8));
        request[14] ^= 1;
        memset(rx, 0x5a, sizeof(rx));
        assert(!ahv_z2_spi_report_short(request, sizeof(request),
                                         rx, sizeof(rx), &id, &stage, 81u));
        assert(rx[0] == 0x5a);
      }
    }
    uint8_t other_report[16] = {0xe6, 0x77, 0, 1};
    memset(rx, 0x5a, sizeof(rx));
    assert(!ahv_z2_spi_report_short(other_report,
                                     sizeof(other_report), rx,
                                     sizeof(rx), &(uint8_t){0},
                                     &(uint8_t){0}, 81u));
    assert(rx[0] == 0x5a);
    uint8_t family_request[16] = {0xe6, 0xd1, 1, 1};
    family_request[14] = 0xb8;
    family_request[15] = 1;
    assert(ahv_z2_spi_report_short(family_request, 16, rx, 16,
                                   &(uint8_t){0}, &(uint8_t){0}, 82));
    assert(rx[3] == 82);
    memset(rx, 0x5a, sizeof(rx));
    assert(!ahv_z2_spi_report_short(family_request, 16, rx, 16,
                                    &(uint8_t){0}, &(uint8_t){0}, 0));
    assert(rx[0] == 0x5a);
    uint8_t status[16] = {0xe1};
    status[14] = 0xe1;
    assert(ahv_z2_spi_command_status(status, 16, rx, 16));
    assert(rx[0] == 0xe1 && rx[8] == 0 && rx[14] == 0xe1);
    uint8_t memread[8] = {0x1c, 0x73, 1, 2, 3, 4};
    memread[7] = 10;
    assert(ahv_z2_spi_memread(memread, 8, rx, 8));
    for (size_t i = 0; i < 8; ++i) assert(rx[i] == 0);
    uint8_t long_ack[8] = {0x1a, 0xa1, 0x18, 0xe1, 0x18, 0xe1, 0x18, 0xe1};
    assert(ahv_z2_spi_long_ack(long_ack, 8, rx, 8));
    assert(rx[0] == 0x4a && rx[1] == 0xd1);
    uint8_t short_write[16] = {0xe4, 0x32, 2, 0x01, 0x02};
    uint16_t write_sum = 0;
    for (size_t i = 0; i < 14; ++i) write_sum += short_write[i];
    short_write[14] = (uint8_t)write_sum;
    short_write[15] = (uint8_t)(write_sum >> 8);
    uint8_t written_id = 0;
    assert(ahv_z2_spi_short_control_write(short_write, 16, rx, 16,
                                           &written_id));
    assert(written_id == 0x32 && rx[0] == 0xe4 && rx[14] == 0xe4);
    short_write[14] ^= 1;
    memset(rx, 0x5a, sizeof(rx));
    assert(!ahv_z2_spi_short_control_write(short_write, 16, rx, 16,
                                            &written_id));
    assert(rx[0] == 0x5a);
    assert(ahv_z2_spi_small_result_read(ack_poll, 2, rx, 2));
    assert(rx[0] == 0 && rx[1] == 0);
    assert(!ahv_z2_spi_small_result_read(ack_poll, 3, rx, 2));
    uint8_t frame_payload[54] = {0x44, 1, 24};
    uint8_t frame_request[16] = {0xea, 1};
    frame_request[14] = 0xeb;
    assert(ahv_z2_spi_frame_length(frame_request, sizeof(frame_request),
                                    rx, sizeof(rx), sizeof(frame_payload)));
    assert(rx[0] == 0xea && rx[1] == 56 && rx[2] == 0 &&
           rx[14] == (uint8_t)(0xea + 56u) && rx[15] == 1u);
    frame_request[0] = 0xeb;
    frame_request[14] = 0xec;
    assert(ahv_z2_spi_frame_length(frame_request, sizeof(frame_request),
                                    rx, sizeof(rx), sizeof(frame_payload)));
    assert(rx[0] == 0xeb && rx[1] == 56 && rx[14] ==
           (uint8_t)(0xeb + 56u));
    frame_request[1] = 2;
    frame_request[14] = 0xed;
    assert(ahv_z2_spi_frame_length(frame_request, sizeof(frame_request),
                                    rx, sizeof(rx), sizeof(frame_payload)));
    frame_request[1] = 3;
    frame_request[14] = 0xee;
    assert(!ahv_z2_spi_frame_length(frame_request, sizeof(frame_request),
                                     rx, sizeof(rx), sizeof(frame_payload)));
    frame_request[1] = 2;
    frame_request[14] = 0xed;
    frame_request[14] ^= 1;
    assert(!ahv_z2_spi_frame_length(frame_request, sizeof(frame_request),
                                     rx, sizeof(rx), sizeof(frame_payload)));
    uint8_t full_request[sizeof(frame_payload) + 7] = {0xea, 1, 1};
    uint8_t full_response[sizeof(full_request)];
    full_request[sizeof(full_request) - 2] = 0xec;
    assert(ahv_z2_spi_frame_data(full_request, sizeof(full_request),
                                  full_response, sizeof(full_response),
                                  frame_payload, sizeof(frame_payload)));
    assert(full_response[0] == 0xea && full_response[2] == 56 &&
           (uint8_t)(full_response[0] + full_response[1] +
                     full_response[2] + full_response[3] +
                     full_response[4]) == 0);
    assert(memcmp(full_response + 5, frame_payload,
                  sizeof(frame_payload)) == 0);
    assert(full_response[sizeof(full_response) - 2] ==
           (uint8_t)(0x44 + 1 + 24));
    uint8_t unaligned_storage[sizeof(full_request) + 1];
    uint8_t *unaligned_response = unaligned_storage + 1;
    assert(ahv_z2_spi_frame_data(full_request, sizeof(full_request),
                                 unaligned_response, sizeof(full_request),
                                 frame_payload, sizeof(frame_payload)));
    assert(memcmp(unaligned_response + 5, frame_payload,
                  sizeof(frame_payload)) == 0);
    assert(unaligned_response[sizeof(full_request) - 2] ==
           (uint8_t)(0x44 + 1 + 24));
    full_request[0] = 0xeb;
    full_request[sizeof(full_request) - 2] = 0xed;
    assert(ahv_z2_spi_frame_data(full_request, sizeof(full_request),
                                  full_response, sizeof(full_response),
                                  frame_payload, sizeof(frame_payload)));
    assert(full_response[0] == 0xeb &&
           (uint8_t)(full_response[0] + full_response[1] +
                     full_response[2] + full_response[3] +
                     full_response[4]) == 0);
    full_request[1] = 2;
    full_request[sizeof(full_request) - 2] = 0xee;
    assert(ahv_z2_spi_frame_data(full_request, sizeof(full_request),
                                  full_response, sizeof(full_response),
                                  frame_payload, sizeof(frame_payload)));
    full_request[1] = 3;
    full_request[sizeof(full_request) - 2] = 0xef;
    assert(!ahv_z2_spi_frame_data(full_request, sizeof(full_request),
                                   full_response, sizeof(full_response),
                                   frame_payload, sizeof(frame_payload)));
    full_request[1] = 2;
    full_request[sizeof(full_request) - 2] = 0xee;
    full_request[sizeof(full_request) - 2] ^= 1;
    assert(!ahv_z2_spi_frame_data(full_request, sizeof(full_request),
                                   full_response, sizeof(full_response),
                                   frame_payload, sizeof(frame_payload)));
    return 0;
}
