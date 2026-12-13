/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../platform/native/pinephone-xnu-storage/transfer.h"

typedef struct {
    uint64_t next_lba;
    uint64_t fail_lba;
    uint64_t fail_write_lba;
    uint64_t write_origin;
    unsigned reads;
    unsigned writes;
    unsigned descriptor_reads;
    unsigned sector_writes;
    unsigned completions;
    unsigned short_copy_at;
    unsigned short_read_at;
    uint64_t descriptor_length;
    uint64_t last_lba;
    uint8_t input[AHV_STORAGE_MAX_REQUEST_BYTES];
    uint8_t output[AHV_STORAGE_MAX_REQUEST_BYTES];
    void *descriptor_cookie;
    void *target;
    void *action;
    void *parameter;
    int32_t status;
    uint32_t actual_lo;
    uint32_t actual_hi;
} Mock;

static int mock_read_sector(void *context, uint64_t lba,
                            uint8_t sector[AHV_STORAGE_SECTOR_BYTES])
{
    Mock *mock = context;
    assert(lba == mock->next_lba);
    mock->reads++;
    mock->next_lba++;
    if (lba == mock->fail_lba) {
        return -1;
    }
    mock->last_lba = lba;
    for (unsigned i = 0; i < AHV_STORAGE_SECTOR_BYTES; i++) {
        sector[i] = (uint8_t)(lba * 17u + i);
    }
    return 0;
}

static int64_t mock_write_descriptor(void *context, void *descriptor,
                                     uint64_t offset,
                                     const uint8_t sector[AHV_STORAGE_SECTOR_BYTES],
                                     uint32_t bytes)
{
    Mock *mock = context;
    assert(descriptor == mock->descriptor_cookie);
    assert(bytes == AHV_STORAGE_SECTOR_BYTES);
    assert(offset == (uint64_t)mock->writes * AHV_STORAGE_SECTOR_BYTES);
    assert(offset + bytes <= mock->descriptor_length);
    for (unsigned i = 0; i < AHV_STORAGE_SECTOR_BYTES; i++) {
        assert(sector[i] == (uint8_t)(mock->last_lba * 17u + i));
    }
    memcpy(mock->output + offset, sector, bytes);
    mock->writes++;
    if (mock->short_copy_at && mock->writes == mock->short_copy_at) {
        return bytes - 1u;
    }
    return bytes;
}

static int64_t mock_read_descriptor(void *context, void *descriptor,
                                    uint64_t offset, uint8_t sector[512],
                                    uint32_t bytes)
{
    Mock *mock = context;
    assert(descriptor == mock->descriptor_cookie);
    assert(bytes == AHV_STORAGE_SECTOR_BYTES);
    assert(offset == (uint64_t)mock->descriptor_reads * bytes);
    assert(offset + bytes <= mock->descriptor_length);
    mock->descriptor_reads++;
    if (mock->short_read_at &&
        mock->descriptor_reads == mock->short_read_at) return bytes - 1u;
    memcpy(sector, mock->input + offset, bytes);
    return bytes;
}

static int mock_write_sector(void *context, uint64_t lba,
                             const uint8_t sector[512])
{
    Mock *mock = context;
    assert(lba == mock->next_lba);
    mock->next_lba++;
    mock->sector_writes++;
    if (lba == mock->fail_write_lba) return -1;
    for (unsigned i = 0; i < AHV_STORAGE_SECTOR_BYTES; i++) {
        uint64_t offset = (lba - mock->write_origin) * 512u + i;
        assert(sector[i] == mock->input[offset]);
    }
    return 0;
}

static void mock_complete(void *context, void *target, void *action,
                          void *parameter, int32_t status,
                          uint32_t actual_lo, uint32_t actual_hi)
{
    Mock *mock = context;
    mock->completions++;
    mock->target = target;
    mock->action = action;
    mock->parameter = parameter;
    mock->status = status;
    mock->actual_lo = actual_lo;
    mock->actual_hi = actual_hi;
}

static Mock fresh_mock(uint64_t first_lba, uint64_t descriptor_length)
{
    Mock mock = {0};
    mock.next_lba = first_lba;
    mock.fail_lba = UINT64_MAX;
    mock.fail_write_lba = UINT64_MAX;
    mock.write_origin = first_lba;
    mock.descriptor_length = descriptor_length;
    mock.descriptor_cookie = (void *)(uintptr_t)0x1234u;
    for (unsigned i = 0; i < sizeof(mock.input); i++) {
        mock.input[i] = (uint8_t)(i * 7u + 3u);
    }
    return mock;
}

static AhvStorageTransferOps ops_for(Mock *mock)
{
    AhvStorageTransferOps ops = {
        .context = mock,
        .read_sector = mock_read_sector,
        .write_sector = mock_write_sector,
        .read_descriptor = mock_read_descriptor,
        .write_descriptor = mock_write_descriptor,
        .complete = mock_complete,
    };
    return ops;
}

static AhvStorageRequest read_request(Mock *mock, uint64_t offset,
                                      uint64_t bytes, uint64_t descriptor_length)
{
    AhvStorageRequest request = {
        .operation = AHV_STORAGE_OPERATION_READ,
        .direction = AHV_STORAGE_DIRECTION_FROM_DEVICE,
        .descriptor = mock->descriptor_cookie,
        .media_blocks = 64,
        .byte_offset = offset,
        .byte_count = bytes,
        .descriptor_length = descriptor_length,
        .completion_target = (void *)(uintptr_t)0x1111u,
        .completion_action = (void *)(uintptr_t)0x2222u,
        .completion_parameter = (void *)(uintptr_t)0x3333u,
    };
    return request;
}

static AhvStorageRequest write_request(Mock *mock, uint64_t offset,
                                       uint64_t bytes, uint64_t first,
                                       uint64_t count)
{
    AhvStorageRequest request = read_request(mock, offset, bytes, bytes);
    request.operation = AHV_STORAGE_OPERATION_WRITE;
    request.direction = AHV_STORAGE_DIRECTION_TO_DEVICE;
    request.writable_first_block = first;
    request.writable_block_count = count;
    return request;
}

static void test_multisector_success(void)
{
    Mock mock = fresh_mock(7, 1536);
    AhvStorageTransferOps ops = ops_for(&mock);
    AhvStorageRequest request = read_request(&mock, 7u * 512u, 1536, 1536);
    assert(ahv_storage_transfer(&ops, &request) == AHV_STORAGE_TRANSFER_OK);
    assert(mock.reads == 3 && mock.writes == 3 && mock.completions == 1);
    assert(mock.target == request.completion_target);
    assert(mock.action == request.completion_action);
    assert(mock.parameter == request.completion_parameter);
    assert(mock.status == 0 && mock.actual_lo == 1536 && mock.actual_hi == 0);
    for (unsigned sector = 0; sector < 3; sector++) {
        for (unsigned byte = 0; byte < AHV_STORAGE_SECTOR_BYTES; byte++) {
            uint64_t lba = 7u + sector;
            assert(mock.output[sector * AHV_STORAGE_SECTOR_BYTES + byte] ==
                   (uint8_t)(lba * 17u + byte));
        }
    }
}

static void assert_no_activity(AhvStorageTransferResult expected,
                               Mock *mock, AhvStorageTransferOps *ops,
                               AhvStorageRequest *request)
{
    assert(ahv_storage_transfer(ops, request) == expected);
    assert(mock->reads == 0 && mock->writes == 0 &&
           mock->descriptor_reads == 0 && mock->sector_writes == 0 &&
           mock->completions == 0);
}

static void test_validation_and_bounds(void)
{
    AhvStorageTransferOps ops;
    AhvStorageRequest request;
    Mock mock;

    mock = fresh_mock(0, 1024);
    ops = ops_for(&mock);
    request = read_request(&mock, 1, 512, 1024);
    assert_no_activity(AHV_STORAGE_TRANSFER_INVALID, &mock, &ops, &request);

    mock = fresh_mock(0, 1024);
    ops = ops_for(&mock);
    request = read_request(&mock, 0, 511, 1024);
    assert_no_activity(AHV_STORAGE_TRANSFER_INVALID, &mock, &ops, &request);

    mock = fresh_mock(0, 1024);
    ops = ops_for(&mock);
    request = read_request(&mock, 0, 0, 1024);
    assert_no_activity(AHV_STORAGE_TRANSFER_INVALID, &mock, &ops, &request);

    mock = fresh_mock(0, 511);
    ops = ops_for(&mock);
    request = read_request(&mock, 0, 512, 511);
    assert_no_activity(AHV_STORAGE_TRANSFER_INVALID, &mock, &ops, &request);

    mock = fresh_mock(0, 512);
    ops = ops_for(&mock);
    request = read_request(&mock, 0, 512, 512);
    request.direction = AHV_STORAGE_DIRECTION_TO_DEVICE;
    assert_no_activity(AHV_STORAGE_TRANSFER_INVALID, &mock, &ops, &request);

    mock = fresh_mock(63, 1024);
    ops = ops_for(&mock);
    request = read_request(&mock, 63u * 512u, 1024, 1024);
    assert_no_activity(AHV_STORAGE_TRANSFER_BOUNDS, &mock, &ops, &request);

    mock = fresh_mock(0, 512);
    ops = ops_for(&mock);
    request = read_request(&mock, UINT64_MAX - 511u, 512, 512);
    assert_no_activity(AHV_STORAGE_TRANSFER_BOUNDS, &mock, &ops, &request);

    mock = fresh_mock(0, AHV_STORAGE_MAX_REQUEST_BYTES + 512u);
    ops = ops_for(&mock);
    request = read_request(&mock, 0, AHV_STORAGE_MAX_REQUEST_BYTES + 512u,
                           AHV_STORAGE_MAX_REQUEST_BYTES + 512u);
    assert_no_activity(AHV_STORAGE_TRANSFER_TOO_LARGE, &mock, &ops, &request);

    mock = fresh_mock(0, 512);
    ops = ops_for(&mock);
    request = read_request(&mock, 0, 512, 512);
    request.operation = AHV_STORAGE_OPERATION_WRITE;
    assert_no_activity(AHV_STORAGE_TRANSFER_INVALID, &mock, &ops, &request);
}

static void test_write_success_and_protection(void)
{
    Mock mock = fresh_mock(12, 1024);
    AhvStorageTransferOps ops = ops_for(&mock);
    AhvStorageRequest request = write_request(&mock, 12u * 512u, 1024, 12, 2);
    assert(ahv_storage_transfer(&ops, &request) == AHV_STORAGE_TRANSFER_OK);
    assert(mock.descriptor_reads == 2 && mock.sector_writes == 2);
    assert(mock.reads == 0 && mock.writes == 0 && mock.completions == 1);
    assert(mock.status == 0 && mock.actual_lo == 1024 && mock.actual_hi == 0);

    mock = fresh_mock(12, 512);
    ops = ops_for(&mock);
    request = write_request(&mock, 12u * 512u, 512, 0, 0);
    assert(ahv_storage_transfer(&ops, &request) ==
           AHV_STORAGE_TRANSFER_WRITE_PROTECTED);
    assert(mock.descriptor_reads == 0 && mock.sector_writes == 0 &&
           mock.completions == 0);

    mock = fresh_mock(11, 1024);
    ops = ops_for(&mock);
    request = write_request(&mock, 11u * 512u, 1024, 12, 2);
    assert(ahv_storage_transfer(&ops, &request) ==
           AHV_STORAGE_TRANSFER_WRITE_PROTECTED);
    assert(mock.descriptor_reads == 0 && mock.sector_writes == 0);

    mock = fresh_mock(13, 1024);
    ops = ops_for(&mock);
    request = write_request(&mock, 13u * 512u, 1024, 12, 2);
    assert(ahv_storage_transfer(&ops, &request) ==
           AHV_STORAGE_TRANSFER_WRITE_PROTECTED);
    assert(mock.descriptor_reads == 0 && mock.sector_writes == 0);

    mock = fresh_mock(15, 512);
    ops = ops_for(&mock);
    request = write_request(&mock, 15u * 512u, 512, 12, 2);
    assert(ahv_storage_transfer(&ops, &request) ==
           AHV_STORAGE_TRANSFER_WRITE_PROTECTED);
    assert(mock.descriptor_reads == 0 && mock.sector_writes == 0);

    mock = fresh_mock(12, 512);
    ops = ops_for(&mock);
    request = write_request(&mock, 12u * 512u, 512, 63, 2);
    assert(ahv_storage_transfer(&ops, &request) == AHV_STORAGE_TRANSFER_BOUNDS);
    assert(mock.descriptor_reads == 0 && mock.sector_writes == 0);
}

static void test_write_failures_do_not_complete(void)
{
    Mock mock = fresh_mock(12, 1024);
    mock.short_read_at = 2;
    AhvStorageTransferOps ops = ops_for(&mock);
    AhvStorageRequest request = write_request(&mock, 12u * 512u, 1024, 12, 2);
    assert(ahv_storage_transfer(&ops, &request) == AHV_STORAGE_TRANSFER_COPY_FAILED);
    assert(mock.descriptor_reads == 2 && mock.sector_writes == 1 &&
           mock.completions == 0);

    mock = fresh_mock(12, 1024);
    mock.fail_write_lba = 13;
    ops = ops_for(&mock);
    request = write_request(&mock, 12u * 512u, 1024, 12, 2);
    assert(ahv_storage_transfer(&ops, &request) ==
           AHV_STORAGE_TRANSFER_WRITE_FAILED);
    assert(mock.descriptor_reads == 2 && mock.sector_writes == 2 &&
           mock.completions == 0);
}

static void test_request_queue_fifo_and_capacity(void)
{
    AhvStorageQueue queue = {0};
    AhvStorageRequest request = {0};
    AhvStorageRequest popped = {0};
    assert(!ahv_storage_queue_pop(&queue, &popped));
    for (uint32_t i = 0; i < AHV_STORAGE_QUEUE_CAPACITY; ++i) {
        request.byte_offset = (uint64_t)i * AHV_STORAGE_SECTOR_BYTES;
        request.submit_return_pc = (uintptr_t)(0x1000u + i * 4u);
        assert(ahv_storage_queue_push(&queue, &request));
    }
    assert(queue.count == AHV_STORAGE_QUEUE_CAPACITY);
    assert(!ahv_storage_queue_push(&queue, &request));
    for (uint32_t i = 0; i < AHV_STORAGE_QUEUE_CAPACITY / 2u; ++i) {
        assert(ahv_storage_queue_pop(&queue, &popped));
        assert(popped.byte_offset == (uint64_t)i * AHV_STORAGE_SECTOR_BYTES);
        assert(popped.submit_return_pc == (uintptr_t)(0x1000u + i * 4u));
    }
    for (uint32_t i = AHV_STORAGE_QUEUE_CAPACITY;
         i < AHV_STORAGE_QUEUE_CAPACITY + AHV_STORAGE_QUEUE_CAPACITY / 2u;
         ++i) {
        request.byte_offset = (uint64_t)i * AHV_STORAGE_SECTOR_BYTES;
        request.submit_return_pc = (uintptr_t)(0x1000u + i * 4u);
        assert(ahv_storage_queue_push(&queue, &request));
    }
    for (uint32_t i = AHV_STORAGE_QUEUE_CAPACITY / 2u;
         i < AHV_STORAGE_QUEUE_CAPACITY + AHV_STORAGE_QUEUE_CAPACITY / 2u;
         ++i) {
        assert(ahv_storage_queue_pop(&queue, &popped));
        assert(popped.byte_offset == (uint64_t)i * AHV_STORAGE_SECTOR_BYTES);
        assert(popped.submit_return_pc == (uintptr_t)(0x1000u + i * 4u));
    }
    assert(queue.count == 0);
    assert(!ahv_storage_queue_pop(&queue, &popped));
}

static void test_failures_never_complete_successfully(void)
{
    Mock mock = fresh_mock(4, 1536);
    mock.fail_lba = 5;
    AhvStorageTransferOps ops = ops_for(&mock);
    AhvStorageRequest request = read_request(&mock, 4u * 512u, 1536, 1536);
    assert(ahv_storage_transfer(&ops, &request) ==
           AHV_STORAGE_TRANSFER_READ_FAILED);
    assert(mock.reads == 2 && mock.writes == 1 && mock.completions == 0);

    mock = fresh_mock(4, 1536);
    mock.short_copy_at = 2;
    ops = ops_for(&mock);
    request = read_request(&mock, 4u * 512u, 1536, 1536);
    assert(ahv_storage_transfer(&ops, &request) ==
           AHV_STORAGE_TRANSFER_COPY_FAILED);
    assert(mock.reads == 2 && mock.writes == 2 && mock.completions == 0);
}

int main(void)
{
    test_multisector_success();
    test_validation_and_bounds();
    test_failures_never_complete_successfully();
    test_write_success_and_protection();
    test_write_failures_do_not_complete();
    test_request_queue_fifo_and_capacity();
    puts("storage_transfer_test: PASS");
    return 0;
}
