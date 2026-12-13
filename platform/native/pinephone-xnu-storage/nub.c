/* SPDX-License-Identifier: MIT
 * Original concrete nub for bounded, explicitly bound native storage.
 * The runtime supplies inherited tables and all kernel bindings. No Apple
 * code or address is embedded here. Writes require a bounded fixture opt-in.
 */
#include "nub.h"
#include "mmc_transport.h"
#include "transfer.h"
#include "complete.h"
#include "emmc_board.h"
#include "emmc_transport.h"
#include "order.h"
#include "window.h"
#include "cow.h"

#define UNSUPPORTED ((int32_t)0xe00002c7u)
#define IO_ERROR ((int32_t)0xe00002bcu)
#define BAD_ARGUMENT ((int32_t)0xe00002c2u)
#ifndef AHV_MMC_TRACE_TRANSFERS
#define AHV_MMC_TRACE_TRANSFERS 1
#endif
#ifdef AHV_MMC_DATA_WRITE_PROBE
#ifndef AHV_MMC_WRITE_DELAY_MS
#define AHV_MMC_WRITE_DELAY_MS 0u
#endif
#endif
_Static_assert(sizeof(uintptr_t) == 4, "legacy runtime requires AArch32 pointers");

#define OBJECT_TABLE_WORDS (AHV_MMC_OBJECT_TABLE_BYTES / 4u)
#define META_TABLE_WORDS (AHV_MMC_META_TABLE_BYTES / 4u)
#define META_WORDS (AHV_MMC_META_BYTES / 4u)

typedef struct AhvMmcOverflow {
    struct AhvMmcOverflow *next;
    AhvStorageRequest request;
} AhvMmcOverflow;

static struct {
    AhvMmcNubBindings api;
    AhvMmcNubLayout layout;
    AhvStorageWindow window;
    AhvStorageCow cow;
    uintptr_t meta[META_WORDS];
    uintptr_t meta_table[META_TABLE_WORDS];
    uintptr_t object_table[OBJECT_TABLE_WORDS];
    A64MmcTransport mmc;
    AhvEmmcBoardState emmc_board;
    AhvEmmcCard emmc;
    uintptr_t emmc_pio;
    uintptr_t emmc_ccu;
    uintptr_t emmc_host;
    uint32_t sector_words[128];
    void *object;
    unsigned phase;
    unsigned last_present;
    unsigned ready;
    unsigned worker_active;
    void *completion_call;
    void *queue_lock;
    AhvStorageQueue queue;
    AhvMmcOverflow *overflow_head;
    AhvMmcOverflow *overflow_tail;
    unsigned overflow_uses;
    unsigned overflow_pending;
    AhvStorageOrder order;
    unsigned emmc_fast_clock;
    unsigned emmc_fallback_logged;
} state __attribute__((section(".data"))) = {0};

/* Export the counter itself so paired modules do not depend on state layout. */
unsigned ahv_mmc_completion_counter __attribute__((section(".data"))) = 0;

static uint32_t board_read32(void *context, uint32_t address);
static void board_write32(void *context, uint32_t address, uint32_t value);
static uint32_t card_read32(void *context, uint32_t offset);
static void card_write32(void *context, uint32_t offset, uint32_t value);
static void emmc_delay(void *context, uint32_t microseconds);
static int emmc_power_ready(void *context);

static AhvEmmcBoardIo emmc_board_io(void)
{
    AhvEmmcBoardIo io = {
        .read32 = board_read32, .write32 = board_write32,
        .delay_us = emmc_delay, .power_ready = emmc_power_ready,
        .exclusive_owner = 1, .max_update_polls = 10000u
    };
    return io;
}

static AhvEmmcIo emmc_card_io(void)
{
    AhvEmmcIo io = {
        .read32 = card_read32, .write32 = card_write32,
        .delay_us = emmc_delay, .max_polls = 100000u
    };
    return io;
}

static const char class_name[] = "AppleHVA64MMCBlockDevice";
#define ENTRY(name) extern void ahv_mmc_##name##_entry(void)
ENTRY(alloc); ENTRY(meta_destruct); ENTRY(destruct); ENTRY(delete); ENTRY(get_meta);
ENTRY(unsupported); ENTRY(capacities); ENTRY(sync); ENTRY(vendor);
ENTRY(product); ENTRY(revision); ENTRY(info); ENTRY(block_size);
ENTRY(false); ENTRY(true); ENTRY(max_transfer); ENTRY(max_block);
ENTRY(media); ENTRY(poll); ENTRY(read); ENTRY(deliver);
#undef ENTRY

void *ahv_mmc_get_meta(void *object)
{
    (void)object;
    return state.meta;
}

void *ahv_mmc_alloc(void *meta)
{
    (void)meta;
    void *object = state.api.object_alloc(state.layout.object_bytes);
    if (object) {
        state.api.object_construct(object, state.meta);
        *(uintptr_t **)object = state.object_table;
        state.api.instance_constructed(state.meta);
    }
    return object;
}

void ahv_mmc_meta_destruct(void *meta)
{
    *(uintptr_t **)meta = state.meta_table;
    state.api.meta_destruct(meta);
}

void ahv_mmc_destruct(void *object)
{
    *(uintptr_t **)object = state.object_table;
    state.api.object_destruct(object);
}

void ahv_mmc_delete(void *object)
{
    ahv_mmc_destruct(object);
    state.api.object_delete(object, state.layout.object_bytes);
}

int32_t ahv_mmc_unsupported(void *object)
{
    (void)object;
    return UNSUPPORTED;
}

uint32_t ahv_mmc_capacities(void *object, uint32_t *capacity, uint32_t maximum)
{
    (void)object; (void)capacity; (void)maximum;
    return 0; /* Formatting is not offered. */
}

static void order_lock(void *context)
{
    (void)context;
    state.api.queue_lock(state.queue_lock);
}

static void order_unlock(void *context)
{
    (void)context;
    state.api.queue_unlock(state.queue_lock);
}

static void *order_current_thread(void *context)
{
    (void)context;
    return state.api.current_thread();
}

static void order_sleep_ms(void *context, uint32_t milliseconds)
{
    (void)context;
    state.api.sleep_ms(milliseconds);
}

int32_t ahv_mmc_sync(void *object)
{
    (void)object;
    if (!state.api.writes_enabled) return 0;
    AhvStorageOrderOps ops = {0, order_lock, order_unlock,
                              order_current_thread, order_sleep_ms};
    uint32_t waited = 0;
    AhvStorageSyncResult result = ahv_storage_order_sync(&state.order, &ops,
                                                          60000u, &waited);
    if (result != AHV_STORAGE_SYNC_OK)
        state.api.log("AppleHV MMC: sync failed reason=%u waited-ms=%u\n",
                      result, waited);
    return result == AHV_STORAGE_SYNC_OK ? 0 : IO_ERROR;
}

/* Called only from the BSD reboot thread, after filesystem unmount. A failed
 * check must prevent the platform's immediate watchdog reset. */
int32_t ahv_mmc_shutdown_drain(void)
{
    if (!state.api.writes_enabled) return 0;
    int32_t result = ahv_mmc_sync(0);
    if (result) return result;
    if (state.api.volatile_data_bytes) {
        int guards = ahv_storage_cow_guards(&state.cow);
        state.api.log("AppleHV MMC: volatile data used=%u capacity=%u guards=%u physical-writes=0\n",
                      state.cow.used, state.cow.capacity, guards);
        return guards ? 0 : IO_ERROR;
    }
    if (state.api.controller_profile != AHV_MMC_PROFILE_EMMC2)
        return 0;
    AhvEmmcResult ready = ahv_emmc_wait_user_ready(&state.emmc);
    if (ready != AHV_EMMC_OK) {
        state.api.log("AHV MMC: drain fail r=%u cmd=%u st=%08x resp=%08x\n",
                      ready, state.emmc.failed_command,
                      state.emmc.last_status, state.emmc.last_response);
        return IO_ERROR;
    }
    return 0;
}

const char *ahv_mmc_vendor(void *object) { (void)object; return "AppleHV"; }
const char *ahv_mmc_product(void *object)
{
    (void)object;
    return state.api.controller_profile == AHV_MMC_PROFILE_EMMC2 ?
           "A64 MMC2 eMMC" : "A64 MMC0 fixture";
}
const char *ahv_mmc_revision(void *object) { (void)object; return "0.1"; }
const char *ahv_mmc_info(void *object)
{
    (void)object;
    if (state.api.volatile_data_bytes) return "disposable RAM data overlay";
    return state.api.writes_enabled ? "bounded write diagnostic" :
                                      "read-only diagnostic";
}

int32_t ahv_mmc_block_size(void *object, uint32_t *value)
{
    (void)object;
    if (!value) return BAD_ARGUMENT;
    value[0] = 512; value[1] = 0;
    return 0;
}

int32_t ahv_mmc_false(void *object, uint8_t *value)
{
    (void)object;
    if (!value) return BAD_ARGUMENT;
    *value = 0;
    return 0;
}

int32_t ahv_mmc_true(void *object, uint8_t *value)
{
    (void)object;
    if (!value) return BAD_ARGUMENT;
    *value = 1;
    return 0;
}

/* Explicit words preserve the legacy r1/r2 UInt64, r3 output convention. */
int32_t ahv_mmc_max_transfer(void *object, uint32_t low, uint32_t high,
                            uint32_t *value)
{
    (void)object;
    if (!value || low != 512 || high) return BAD_ARGUMENT;
    value[0] = AHV_STORAGE_MAX_REQUEST_BYTES; value[1] = 0;
    return 0;
}

int32_t ahv_mmc_max_block(void *object, uint32_t *value)
{
    (void)object;
    if (!value || !state.window.blocks) return BAD_ARGUMENT;
    value[0] = state.window.blocks - 1; value[1] = 0;
    return 0;
}

int32_t ahv_mmc_media(void *object, uint8_t *present, uint8_t *changed)
{
    (void)object;
    if (!present || !changed) return BAD_ARGUMENT;
    unsigned current = state.api.controller_profile == AHV_MMC_PROFILE_EMMC2 ?
        state.ready && state.emmc.ready :
        state.ready && (*(volatile uint32_t *)(state.mmc.base + 0x3c) & 0x100u);
    current = !!current;
    *present = (uint8_t)current;
    *changed = (uint8_t)(current != state.last_present);
    state.last_present = current;
    return 0;
}

int32_t ahv_mmc_poll(void *object, uint8_t *required, uint8_t *expensive)
{
    (void)object;
    if (!required || !expensive) return BAD_ARGUMENT;
    *required = 1; *expensive = 0;
    return 0;
}

static int emmc_downgrade_after_io_error(AhvEmmcResult failure,
                                          uint32_t interrupt)
{
    if (!state.emmc_fast_clock ||
        (failure != AHV_EMMC_TIMEOUT &&
         failure != AHV_EMMC_CONTROLLER_ERROR)) return 0;
    /* A failed write may have reached the card; never replay it here. A
     * failed read can be retried once after re-identification at 400 kHz. */
    state.emmc_fast_clock = 0;
    AhvEmmcBoardResult clock = ahv_emmc_board_set_data_clock(
        &state.emmc_board, emmc_board_io(), 400000u);
    if (!state.emmc_fallback_logged) {
        state.api.log("AHV MMC2: fallback 400k r=%u irq=%x clk=%u\n",
                      failure, interrupt, clock);
        state.emmc_fallback_logged = 1;
    }
    if (clock != AHV_EMMC_BOARD_OK) return 0;
    AhvEmmcResult card = ahv_emmc_init_read_only(&state.emmc, emmc_card_io());
    if (card != AHV_EMMC_OK || state.emmc.sectors != state.api.fixture_blocks)
        return 0;
    if (state.api.writes_enabled && !state.api.volatile_data_bytes &&
        ahv_emmc_arm_user_writes(&state.emmc) != AHV_EMMC_OK) return 0;
    return 1;
}

static int read_sector(void *context, uint64_t block, uint8_t *sector)
{
    (void)context;
    uint32_t physical_block;
    if (!ahv_storage_window_translate(&state.window, block, &physical_block))
        return -1;
    if (state.api.volatile_data_bytes) {
        AhvStorageCowResult result = ahv_storage_cow_read(&state.cow, block, sector);
        if (result == AHV_STORAGE_COW_OK) return 0;
        if (result != AHV_STORAGE_COW_MISS) return -1;
    }
    if (state.api.controller_profile == AHV_MMC_PROFILE_EMMC2) {
        AhvEmmcResult result = ahv_emmc_read_user_sector(&state.emmc,
                                                          physical_block, sector);
        if (result != AHV_EMMC_OK &&
            emmc_downgrade_after_io_error(result, state.emmc.last_interrupt))
            result = ahv_emmc_read_user_sector(&state.emmc,
                                               physical_block, sector);
        if (result != AHV_EMMC_OK) {
            state.ready = 0;
            state.api.log("AHV MMC2: CMD17 fail b=%u r=%u cmd=%u irq=%x resp=%x\n",
                          (unsigned)block, result, state.emmc.failed_command,
                          state.emmc.last_interrupt, state.emmc.last_response);
            return -1;
        }
#if AHV_MMC_TRACE_TRANSFERS
        uint32_t checksum = 2166136261u;
        for (unsigned i = 0; i < 512; i++) checksum = (checksum ^ sector[i]) * 16777619u;
        state.api.log("AppleHV MMC2: sector=%u fnv=%x\n", (unsigned)block, checksum);
#endif
        return 0;
    }
    a64_mmc_start_read(&state.mmc, physical_block * 512u);
    uint32_t status = 0;
    for (unsigned spin = 0; spin < 1000000; spin++) {
        status = a64_mmc_command_status(&state.mmc);
        if (status & 6u) break;
    }
    if ((status & 6u) != 4u) return -1;
    status = a64_mmc_read_sector(&state.mmc, state.sector_words);
    if ((status & 14u) != 12u) return -1;
    const uint8_t *bytes = (const uint8_t *)state.sector_words;
    for (unsigned i = 0; i < 512; i++) sector[i] = bytes[i];
#if AHV_MMC_TRACE_TRANSFERS
    uint32_t checksum = 2166136261u;
    for (unsigned i = 0; i < 512; i++) checksum = (checksum ^ sector[i]) * 16777619u;
    state.api.log("AppleHV MMC: sector=%u status=%x fnv=%x\n",
                  (unsigned)block, status, checksum);
#endif
    return 0;
}

static int64_t copy_descriptor(void *context, void *descriptor, uint64_t offset,
                               const uint8_t *sector, uint32_t bytes)
{
    (void)context;
    if (offset > UINT32_MAX) return -1;
    uint32_t copied = state.api.descriptor_write(descriptor, (uint32_t)offset,
                                                sector, bytes);
#if AHV_MMC_TRACE_TRANSFERS
    state.api.log("AppleHV MMC: descriptor copied=%u offset=%u\n", copied,
                  (unsigned)offset);
#endif
    return copied;
}

static int write_sector(void *context, uint64_t block, const uint8_t *sector)
{
    (void)context;
    uint32_t physical_block;
    if (!ahv_storage_window_translate(&state.window, block, &physical_block))
        return -1;
    /* Fail closed on every RAM-overlay error. No physical-write fallback. */
    if (state.api.volatile_data_bytes)
        return ahv_storage_cow_write(&state.cow, block, sector) ==
               AHV_STORAGE_COW_OK ? 0 : -1;
    if (state.api.controller_profile == AHV_MMC_PROFILE_EMMC2) {
        AhvEmmcResult result = ahv_emmc_write_user_sector(&state.emmc,
                                                           physical_block, sector);
        if (result != AHV_EMMC_OK) {
            state.api.log("AHV MMC2: CMD24 fail b=%u r=%u cmd=%u irq=%x resp=%x words=%u fifo=%u data=%u busy=%u st=%x\n",
                          (unsigned)block, result, state.emmc.failed_command,
                          state.emmc.last_interrupt, state.emmc.last_response,
                          state.emmc.last_data_words, state.emmc.last_fifo_wait_us,
                          state.emmc.last_data_wait_us, state.emmc.last_busy_wait_us,
                          state.emmc.last_status);
            unsigned recovered = emmc_downgrade_after_io_error(
                result, state.emmc.last_interrupt);
            if (!recovered) state.ready = 0;
            return -1;
        }
#if AHV_MMC_TRACE_TRANSFERS
        uint32_t checksum = 2166136261u;
        for (unsigned i = 0; i < 512; i++) checksum = (checksum ^ sector[i]) * 16777619u;
        state.api.log("AppleHV MMC2: write sector=%u fnv=%x\n",
                      (unsigned)block, checksum);
#endif
        return 0;
    }
    uint8_t *words = (uint8_t *)state.sector_words;
    for (unsigned i = 0; i < 512; i++) words[i] = sector[i];
    a64_mmc_start_write(&state.mmc, physical_block * 512u);
    uint32_t status = 0;
    for (unsigned spin = 0; spin < 1000000; spin++) {
        status = a64_mmc_command_status(&state.mmc);
        if (status & 6u) break;
    }
    if ((status & 6u) != 4u) return -1;
    status = a64_mmc_write_sector(&state.mmc, state.sector_words);
#if AHV_MMC_TRACE_TRANSFERS
    uint32_t checksum = 2166136261u;
    for (unsigned i = 0; i < 512; i++) checksum = (checksum ^ sector[i]) * 16777619u;
    state.api.log("AppleHV MMC: write sector=%u status=%x fnv=%x\n",
                  (unsigned)block, status, checksum);
#endif
    return (status & 14u) == 12u ? 0 : -1;
}

typedef struct {
    unsigned called;
    int32_t status;
    uint32_t low;
    uint32_t high;
#ifdef AHV_MMC_DATA_WRITE_PROBE
    uint32_t write_copy_hash;
    uint32_t write_probe_valid;
#endif
} AhvMmcCompletion;

static int64_t read_descriptor(void *context, void *descriptor, uint64_t offset,
                               uint8_t *sector, uint32_t bytes)
{
    if (offset > UINT32_MAX) return -1;
    uint32_t copied = state.api.descriptor_read(descriptor, (uint32_t)offset,
                                                 sector, bytes);
#ifdef AHV_MMC_DATA_WRITE_PROBE
    AhvMmcCompletion *probe = (AhvMmcCompletion *)context;
    if (probe->write_probe_valid && copied == 512u)
        for (unsigned i = 0; i < 512u; i++)
            probe->write_copy_hash =
                (probe->write_copy_hash ^ sector[i]) * 16777619u;
#else
    (void)context;
#endif
#if AHV_MMC_TRACE_TRANSFERS
    state.api.log("AppleHV MMC: descriptor read=%u offset=%u\n", copied,
                  (unsigned)offset);
#endif
    return copied;
}

#ifdef AHV_MMC_DATA_WRITE_PROBE
/* Read the descriptor at submission; the worker hashes its independent copy. */
static int write_submission_hash(void *descriptor, uint32_t count,
                                 uint32_t *hash)
{
    uint8_t sector[512];
    uint32_t value = 2166136261u;
    for (uint32_t i = 0; i < count; ++i) {
        if (state.api.descriptor_read(descriptor, i * 512u, sector, 512u) != 512u)
            return 0;
        for (unsigned j = 0; j < 512u; ++j)
            value = (value ^ sector[j]) * 16777619u;
    }
    *hash = value;
    return 1;
}
#endif

static void capture_completion(void *context, void *target, void *action,
                               void *parameter, int32_t status,
                               uint32_t low, uint32_t high)
{
    (void)target; (void)action; (void)parameter;
    AhvMmcCompletion *completion = (AhvMmcCompletion *)context;
    completion->called++;
    completion->status = status;
    completion->low = low;
    completion->high = high;
}

static void ahv_mmc_process_request(const AhvStorageRequest *request)
{
#if AHV_MMC_TRACE_TRANSFERS
    state.api.log("AppleHV MMC: request block=%u count=%u length=%u direction=%u\n",
                  (unsigned)(request->byte_offset / 512u),
                  (unsigned)(request->byte_count / 512u),
                  (unsigned)request->descriptor_length, request->direction);
#endif
    AhvMmcCompletion completion;
    completion.called = 0;
    completion.status = 0;
    completion.low = 0;
    completion.high = 0;
#ifdef AHV_MMC_DATA_WRITE_PROBE
    uint64_t first_block = request->byte_offset / 512u;
    completion.write_probe_valid =
        request->operation == AHV_STORAGE_OPERATION_WRITE &&
        first_block >= request->writable_first_block &&
        first_block + request->byte_count / 512u <=
            request->writable_first_block + request->writable_block_count;
    completion.write_copy_hash = 2166136261u;
#if AHV_MMC_WRITE_DELAY_MS
    if (completion.write_probe_valid)
        state.api.sleep_ms(AHV_MMC_WRITE_DELAY_MS);
#endif
#endif
    AhvStorageTransferOps ops = {
        .context = &completion,
        .read_sector = read_sector,
        .write_sector = write_sector,
        .read_descriptor = read_descriptor,
        .write_descriptor = copy_descriptor,
        .complete = capture_completion
    };
    int result = ahv_storage_transfer(&ops, request);
#ifdef AHV_MMC_DATA_WRITE_PROBE
    if (completion.write_probe_valid) {
        static unsigned write_request_id;
        ++write_request_id;
        if (!result && (uint32_t)request->submit_return_pc !=
                       completion.write_copy_hash)
            state.api.log("AHV write mismatch id=%u lba=%u count=%u submit=%x copy=%x\n",
                          write_request_id, (unsigned)first_block,
                          (unsigned)(request->byte_count / 512u),
                          (uint32_t)request->submit_return_pc,
                          completion.write_copy_hash);
    }
#endif
    int32_t status = 0;
    uint32_t low = completion.low, high = completion.high;
    if (result) {
        status = result == AHV_STORAGE_TRANSFER_WRITE_PROTECTED ?
                 UNSUPPORTED : IO_ERROR;
        low = high = 0;
        state.api.log("AppleHV MMC: request failed r=%d b=%u n=%u dir=%u pc=%x first=%u limit=%u\n",
                      result, (unsigned)(request->byte_offset / 512u),
                      (unsigned)(request->byte_count / 512u), request->direction,
                      (unsigned)request->submit_return_pc,
                      (unsigned)request->writable_first_block,
                      (unsigned)request->writable_block_count);
    } else if (completion.called != 1) {
        status = IO_ERROR;
        low = high = 0;
        state.api.log("AppleHV MMC: invalid transfer completion count=%u\n",
                      completion.called);
    } else {
        status = completion.status;
    }
    ++ahv_mmc_completion_counter;
#if AHV_MMC_TRACE_TRANSFERS
    state.api.log("AppleHV MMC: completion=%u status=%x bytes=%u high=%u\n",
                  ahv_mmc_completion_counter, (unsigned)status, low, high);
#else
    if (status)
        state.api.log("AppleHV MMC: completion=%u status=%x bytes=%u high=%u\n",
                      ahv_mmc_completion_counter, (unsigned)status, low, high);
#endif
    /* Account for the completed transfer before its callback. A callback
     * may itself synchronize or submit another request. */
    if (request->operation == AHV_STORAGE_OPERATION_WRITE) {
        state.api.queue_lock(state.queue_lock);
        ahv_storage_order_finish_write(&state.order, status == 0);
        state.api.queue_unlock(state.queue_lock);
    }
    /* A callback may submit another request; worker_active remains set. */
    ahv_legacy_storage_complete(request->completion_target,
                                request->completion_action,
                                request->completion_parameter,
                                status, low, high);
}

void ahv_mmc_deliver(void *context, void *unused)
{
    (void)context; (void)unused;
    state.api.queue_lock(state.queue_lock);
    state.order.worker_thread = state.api.current_thread ?
                                state.api.current_thread() : 0;
    state.api.queue_unlock(state.queue_lock);
    for (;;) {
        AhvStorageRequest request;
        AhvMmcOverflow *overflow = 0;
        state.api.queue_lock(state.queue_lock);
        int have_request = ahv_storage_queue_pop(&state.queue, &request);
        if (!have_request && state.overflow_head) {
            overflow = state.overflow_head;
            state.overflow_head = overflow->next;
            if (!state.overflow_head) state.overflow_tail = 0;
            --state.overflow_pending;
            have_request = 1;
        }
        if (!have_request) {
            state.worker_active = 0;
            state.order.worker_thread = 0;
        }
        state.api.queue_unlock(state.queue_lock);
        if (!have_request) return;

        ahv_mmc_process_request(overflow ? &overflow->request : &request);
        if (overflow) state.api.object_delete(overflow, sizeof(*overflow));
    }
}

int32_t ahv_mmc_read(void *object, void *descriptor, uint32_t block,
                     uint32_t count, void *target, void *action, void *parameter,
                     uintptr_t submit_return_pc)
{
    (void)object;
    if (!descriptor) return BAD_ARGUMENT;
    uint32_t length = state.api.descriptor_length(descriptor);
    uint32_t direction = state.api.descriptor_direction(descriptor);
    int writing = direction == AHV_STORAGE_DIRECTION_TO_DEVICE;
    if ((direction != AHV_STORAGE_DIRECTION_FROM_DEVICE && !writing) ||
        (writing ? !state.api.writes_enabled : !state.api.reads_enabled)) {
        if (writing)
            state.api.log("AppleHV MMC: write disabled block=%u count=%u caller=%x\n",
                          block, count, (unsigned)submit_return_pc);
        return UNSUPPORTED;
    }
    if (!state.ready || !action || !count || count > AHV_STORAGE_MAX_REQUEST_SECTORS ||
        length < count * 512u) return BAD_ARGUMENT;
    AhvStorageRequest request = {
        .operation = writing ? AHV_STORAGE_OPERATION_WRITE :
                               AHV_STORAGE_OPERATION_READ,
        .direction = writing ? AHV_STORAGE_DIRECTION_TO_DEVICE :
                               AHV_STORAGE_DIRECTION_FROM_DEVICE,
        .descriptor = descriptor,
        .media_blocks = state.window.blocks,
        .byte_offset = (uint64_t)block * 512u,
        .byte_count = (uint64_t)count * 512u,
        .descriptor_length = length,
        .writable_first_block = state.api.writable_first_block,
        .writable_block_count = state.api.writable_block_count,
        .completion_target = target,
        .completion_action = action,
        .completion_parameter = parameter,
        .submit_return_pc = submit_return_pc
    };
#ifdef AHV_MMC_DATA_WRITE_PROBE
    if (writing && block >= state.api.writable_first_block &&
        (uint64_t)block + count <= (uint64_t)state.api.writable_first_block +
                                   state.api.writable_block_count) {
        uint32_t submit_hash = 0;
        (void)write_submission_hash(descriptor, count, &submit_hash);
        request.submit_return_pc = submit_hash;
    }
#endif
    unsigned waited = 0;
    unsigned depth;
    int start_worker;
    void *submit_thread = state.api.current_thread ?
                          state.api.current_thread() : 0;
    AhvMmcOverflow *overflow = 0;
    for (;;) {
        state.api.queue_lock(state.queue_lock);
        void *worker = state.order.worker_thread;
        int admitted = 0;
        unsigned overflow_used = 0;
        unsigned overflow_pending = 0;
        if (!state.overflow_head)
            admitted = ahv_storage_queue_push(&state.queue, &request);
        if (!admitted && worker && worker == submit_thread && overflow) {
            overflow->next = 0;
            if (state.overflow_tail) state.overflow_tail->next = overflow;
            else state.overflow_head = overflow;
            state.overflow_tail = overflow;
            overflow = 0;
            overflow_used = ++state.overflow_uses;
            overflow_pending = ++state.overflow_pending;
            admitted = 1;
        }
        if (admitted && writing)
            ahv_storage_order_accept_write(&state.order);
        start_worker = !state.worker_active &&
                       (state.queue.count || state.overflow_head);
        if (start_worker) state.worker_active = 1;
        depth = state.queue.count;
        state.api.queue_unlock(state.queue_lock);
        if (overflow_used)
            state.api.log("AppleHV MMC: overflow used=%u pending=%u block=%u\n",
                          overflow_used, overflow_pending, block);
        if (admitted) {
            if (overflow) state.api.object_delete(overflow, sizeof(*overflow));
            break;
        }
        if (start_worker) state.api.call_enter(state.completion_call);
        if (worker && worker == submit_thread) {
            if (!overflow) {
                overflow = state.api.object_alloc(sizeof(*overflow));
                if (!overflow) {
                    state.api.panic("AHV MMC: overflow OOM\n");
                    __builtin_trap();
                }
                volatile unsigned char *to = (volatile unsigned char *)&overflow->request;
                const unsigned char *from = (const unsigned char *)&request;
                for (unsigned i = 0; i < sizeof(request); ++i) to[i] = from[i];
            }
            continue;
        }
        if (waited && (waited & 16383u) == 0)
            state.api.log("AHV: queue waiting b=%u n=%u ms=%u\n",
                          block, count, waited);
        state.api.sleep_ms(1);
        ++waited;
    }
    if (waited)
        state.api.log("AppleHV MMC: queue waited block=%u count=%u ms=%u\n",
                      block, count, waited);
#if AHV_MMC_TRACE_TRANSFERS
    if (depth > 1) state.api.log("AppleHV MMC: queued depth=%u\n", depth);
#else
    (void)depth;
#endif
    if (start_worker) state.api.call_enter(state.completion_call);
    return 0;
}

static uintptr_t emmc_mapping(uint32_t address)
{
    if (address >= AHV_EMMC_BOARD_PIO_BASE &&
        address < AHV_EMMC_BOARD_PIO_BASE + 0x1000u)
        return state.emmc_pio + address - AHV_EMMC_BOARD_PIO_BASE;
    if (address >= AHV_EMMC_BOARD_CCU_BASE &&
        address < AHV_EMMC_BOARD_CCU_BASE + 0x1000u)
        return state.emmc_ccu + address - AHV_EMMC_BOARD_CCU_BASE;
    if (address >= AHV_EMMC_BOARD_MMC2_BASE &&
        address < AHV_EMMC_BOARD_MMC2_BASE + 0x1000u)
        return state.emmc_host + address - AHV_EMMC_BOARD_MMC2_BASE;
    return 0;
}

static uint32_t board_read32(void *context, uint32_t address)
{
    (void)context;
    return *(volatile uint32_t *)emmc_mapping(address);
}

static void board_write32(void *context, uint32_t address, uint32_t value)
{
    (void)context;
    *(volatile uint32_t *)emmc_mapping(address) = value;
}

static uint32_t card_read32(void *context, uint32_t offset)
{
    (void)context;
    return *(volatile uint32_t *)(state.emmc_host + offset);
}

static void card_write32(void *context, uint32_t offset, uint32_t value)
{
    (void)context;
    *(volatile uint32_t *)(state.emmc_host + offset) = value;
}

static void emmc_delay(void *context, uint32_t microseconds)
{
    (void)context;
    state.api.delay_us(microseconds);
}

static int emmc_power_ready(void *context)
{
    (void)context;
    return state.api.emmc_power_ready();
}

int ahv_mmc_nub_bootstrap(const AhvMmcNubBindings *bindings)
{
    return ahv_mmc_nub_bootstrap_with_layout(bindings, &ahv_mmc_legacy_layout);
}

int ahv_mmc_nub_bootstrap_with_layout(const AhvMmcNubBindings *bindings,
                                     const AhvMmcNubLayout *layout)
{
    if (state.phase || !bindings || !ahv_mmc_nub_layout_valid(layout)) return 0;
    if (!bindings->object_vtable || !bindings->meta_vtable ||
        !bindings->parent_meta || !bindings->pre_load || !bindings->post_load ||
        !bindings->meta_construct || !bindings->meta_destruct || !bindings->meta_lookup ||
        !bindings->instance_constructed || !bindings->object_alloc ||
        !bindings->object_delete || !bindings->object_construct ||
        !bindings->object_destruct || !bindings->object_init ||
        !bindings->object_release || !bindings->parent_service ||
        !bindings->attach || !bindings->register_service || !bindings->map_io ||
        !bindings->log || !bindings->panic || !bindings->call_allocate ||
        !bindings->call_enter || !bindings->call_free || !bindings->descriptor_length ||
        !bindings->descriptor_direction || !bindings->descriptor_write ||
        !bindings->queue_lock_alloc || !bindings->queue_lock_free ||
        !bindings->queue_lock || !bindings->queue_unlock ||
        !bindings->fixture_blocks ||
        bindings->controller_profile > AHV_MMC_PROFILE_EMMC2 ||
        (bindings->controller_profile == AHV_MMC_PROFILE_SD0 &&
         bindings->fixture_blocks > 2097152u) ||
        (bindings->controller_profile == AHV_MMC_PROFILE_EMMC2 &&
         (!bindings->delay_us || !bindings->emmc_power_ready ||
          !bindings->emmc_exclusive_owner))) return 0;
    AhvStorageWindow window;
    if (!ahv_storage_window_init(&window, bindings->fixture_blocks,
          bindings->logical_first_block, bindings->logical_block_count)) return 0;
    if (bindings->writes_enabled &&
        (!bindings->descriptor_read || !bindings->current_thread ||
         !bindings->sleep_ms || !bindings->writable_block_count ||
         bindings->writable_first_block >= window.blocks ||
         bindings->writable_block_count >
             window.blocks - bindings->writable_first_block)) return 0;
    if (bindings->volatile_data_physical || bindings->volatile_data_bytes) {
        if (!bindings->writes_enabled || !bindings->volatile_data_physical ||
            !bindings->volatile_data_bytes ||
            (bindings->volatile_data_physical & 0xfffu) ||
            (bindings->volatile_data_bytes & 0xfffu) ||
            bindings->volatile_data_bytes >
                UINT32_MAX - bindings->volatile_data_physical) return 0;
    }
    const unsigned char *source = (const unsigned char *)bindings;
    volatile unsigned char *destination = (volatile unsigned char *)&state.api;
    for (unsigned i = 0; i < sizeof(state.api); i++) destination[i] = source[i];
    source = (const unsigned char *)layout;
    destination = (volatile unsigned char *)&state.layout;
    for (unsigned i = 0; i < sizeof(state.layout); i++) destination[i] = source[i];
    state.window = window;
    if (state.api.meta_lookup("IOBlockStorageDevice") != state.api.parent_meta) {
        state.api.log("AHV MMC: missing base class\n");
        return 0;
    }
    state.phase = 1;
    state.api.log("AppleHV MMC: bootstrap begin\n");
    if (state.api.volatile_data_bytes) {
        uintptr_t ram = state.api.map_io(state.api.volatile_data_physical,
                                         state.api.volatile_data_bytes);
        if (!ram || !ahv_storage_cow_init(&state.cow, (void *)ram,
                state.api.volatile_data_bytes, state.api.writable_first_block,
                state.api.writable_block_count)) return 0;
        state.api.log("AppleHV MMC: volatile data pa=%x bytes=%u blocks=%u..%u capacity=%u physical-writes=0\n",
                      state.api.volatile_data_physical, state.api.volatile_data_bytes,
                      state.cow.first_block, state.cow.first_block + state.cow.blocks - 1u,
                      state.cow.capacity);
    }
    if (state.window.first_block || state.window.blocks != state.api.fixture_blocks)
        state.api.log("AppleHV MMC: logical disk origin=%u blocks=%u physical=%u\n",
                      state.window.first_block, state.window.blocks,
                      state.api.fixture_blocks);
#define METHOD(slot, name) [AHV_MMC_SLOT_##slot] = (uintptr_t)ahv_mmc_##name##_entry
    static const uint32_t object_methods[AHV_MMC_SLOT_COUNT] = {
        METHOD(DESTRUCT, destruct), METHOD(DELETE, delete),
        METHOD(GET_META, get_meta), METHOD(READ32, read),
        METHOD(EJECT, unsupported), METHOD(FORMAT, unsupported),
        METHOD(CAPACITIES, capacities), METHOD(LOCK_MEDIA, unsupported),
        METHOD(SYNC, sync), METHOD(VENDOR, vendor), METHOD(PRODUCT, product),
        METHOD(REVISION, revision), METHOD(INFO, info),
        METHOD(BLOCK_SIZE, block_size), METHOD(EJECTABLE, false),
        METHOD(LOCKABLE, false), METHOD(MAX_READ, max_transfer),
        METHOD(MAX_WRITE, max_transfer), METHOD(MAX_BLOCK, max_block),
        METHOD(MEDIA, media), METHOD(POLL, poll), METHOD(REMOVABLE, true),
        METHOD(WRITE_PROTECTED, true)
    };
#undef METHOD
    static const uint32_t meta_methods[AHV_MMC_META_SLOT_COUNT] = {
        [AHV_MMC_META_DESTRUCT] = (uintptr_t)ahv_mmc_meta_destruct_entry,
        [AHV_MMC_META_DELETE] = (uintptr_t)ahv_mmc_meta_destruct_entry,
        [AHV_MMC_META_ALLOC] = (uintptr_t)ahv_mmc_alloc_entry
    };
    if (!ahv_mmc_nub_prepare_tables(&state.layout,
            state.api.object_vtable, state.api.meta_vtable,
            state.object_table, OBJECT_TABLE_WORDS,
            state.meta_table, META_TABLE_WORDS, object_methods, meta_methods)) return 0;
    if (state.api.writes_enabled)
        state.object_table[state.layout.object_slots[AHV_MMC_SLOT_WRITE_PROTECTED] / 4u] =
            (uintptr_t)ahv_mmc_false_entry;
    void *handle = state.api.pre_load("org.applehv.A64MMC");
    if (!handle) {
        state.api.panic("AppleHV MMC: preModLoad failed");
        return 0;
    }
    state.api.meta_construct(state.meta, class_name, state.api.parent_meta,
                              state.layout.object_bytes);
    state.meta[0] = (uintptr_t)state.meta_table;
    int32_t registration = state.api.post_load(handle);
    state.api.log("AppleHV MMC: meta registration=%x lookup=%p expected=%p\n",
                  registration, state.api.meta_lookup(class_name), state.meta);
    if (registration || state.api.meta_lookup(class_name) != state.meta ||
        state.meta[state.layout.meta_parent_offset / 4u] !=
            (uintptr_t)state.api.parent_meta) return 0;
    state.api.log("AppleHV MMC: superclass=%p instance-count=%u\n",
                  (void *)state.meta[state.layout.meta_parent_offset / 4u],
                  (unsigned)state.meta[state.layout.meta_count_offset / 4u]);
    if (state.api.controller_profile == AHV_MMC_PROFILE_EMMC2) {
        state.emmc_ccu = state.api.map_io(AHV_EMMC_BOARD_CCU_BASE, 0x1000u);
        state.emmc_host = state.api.map_io(AHV_EMMC_BOARD_MMC2_BASE, 0x1000u);
        if (!state.emmc_ccu || !state.emmc_host) return 0;
        /* PIO PC registers occupy the upper half of the same CCU page. */
        state.emmc_pio = state.emmc_ccu +
                         AHV_EMMC_BOARD_PIO_BASE - AHV_EMMC_BOARD_CCU_BASE;
        AhvEmmcBoardIo board = emmc_board_io();
        AhvEmmcBoardResult prepared = ahv_emmc_board_prepare(&state.emmc_board, board);
        if (prepared != AHV_EMMC_BOARD_OK) {
            state.api.log("AHV MMC2: board fail r=%u stage=%u addr=%x val=%x\n",
                          prepared, state.emmc_board.stage,
                          state.emmc_board.last_address, state.emmc_board.last_value);
            return 0;
        }
        AhvEmmcIo io = emmc_card_io();
        AhvEmmcResult found = ahv_emmc_init_read_only(&state.emmc, io);
        if (found != AHV_EMMC_OK) {
            state.api.log("AHV MMC2: card fail r=%u cmd=%u irq=%x resp=%x\n",
                          found, state.emmc.failed_command,
                          state.emmc.last_interrupt, state.emmc.last_response);
            return 0;
        }
        state.api.log("AppleHV MMC2: capacity blocks=%u expected=%u ext-csd-rev=%u\n",
                      state.emmc.sectors, state.api.fixture_blocks,
                      state.emmc.ext_csd_revision);
        if (state.emmc.sectors != state.api.fixture_blocks) return 0;
        AhvEmmcBoardResult fast = ahv_emmc_board_set_data_clock(
            &state.emmc_board, board, 24000000u);
        if (fast != AHV_EMMC_BOARD_OK) {
            AhvEmmcBoardResult slow = ahv_emmc_board_set_data_clock(
                &state.emmc_board, board, 400000u);
            state.api.log("AppleHV MMC2: 24 MHz setup failed result=%u fallback=%u\n",
                          fast, slow);
            if (slow != AHV_EMMC_BOARD_OK) return 0;
        } else {
            state.emmc_fast_clock = 1;
            state.api.log("AppleHV MMC2: one-bit data clock=24000000 Hz\n");
        }
        if (state.api.writes_enabled && !state.api.volatile_data_bytes) {
            AhvEmmcResult armed = ahv_emmc_arm_user_writes(&state.emmc);
            if (armed != AHV_EMMC_OK) {
                state.api.log("AHV MMC2: write opt-in fail r=%u cache=%u ctl=%u\n",
                              armed, state.emmc.cache_size,
                              state.emmc.cache_control);
                return 0;
            }
            state.api.log("AppleHV MMC2: bounded write opt-in blocks=%u..%u\n",
                          state.api.writable_first_block,
                          state.api.writable_first_block +
                          state.api.writable_block_count - 1u);
        }
    } else {
        uintptr_t mapped = state.api.map_io(0x01c0f000u, 0x1000u);
        if (!mapped || !a64_mmc_init_sdsc(&state.mmc, mapped)) {
            state.api.log("AppleHV MMC: controller init failed command=%u status=%x\n",
                          state.mmc.failed_command, state.mmc.command_status);
            return 0;
        }
        state.api.log("AppleHV MMC: capacity blocks=%u expected=%u\n",
                      state.mmc.capacity_blocks, state.api.fixture_blocks);
        if (state.mmc.capacity_blocks != state.api.fixture_blocks) return 0;
    }
    state.ready = 1;
    state.api.log("AppleHV MMC: controller ready profile=%u RCA=%x\n",
                  state.api.controller_profile,
                  state.api.controller_profile == AHV_MMC_PROFILE_EMMC2 ?
                  0x00010000u : state.mmc.rca);
    state.completion_call = state.api.call_allocate(ahv_mmc_deliver_entry, 0);
    if (!state.completion_call) return 0;
    state.queue_lock = state.api.queue_lock_alloc();
    if (!state.queue_lock) {
        state.api.call_free(state.completion_call);
        state.completion_call = 0;
        return 0;
    }
    void *object = ahv_mmc_alloc(state.meta);
    if (!object) {
        state.api.queue_lock_free(state.queue_lock);
        state.queue_lock = 0;
        state.api.call_free(state.completion_call);
        state.completion_call = 0;
        return 0;
    }
    void *identity = ((void *(*)(void *))state.object_table[
        state.layout.object_slots[AHV_MMC_SLOT_GET_META] / 4u])(object);
    state.api.log("AppleHV MMC: instance identity=%p count=%u\n",
                  identity, (unsigned)state.meta[state.layout.meta_count_offset / 4u]);
    if (identity != state.meta || state.meta[state.layout.meta_count_offset / 4u] != 1) {
        state.api.panic("AppleHV MMC: incorrect class identity or instance count");
        return 0;
    }
    if (!state.api.object_init(object, 0)) {
        state.api.object_release(object);
        state.api.queue_lock_free(state.queue_lock);
        state.queue_lock = 0;
        state.api.call_free(state.completion_call);
        state.completion_call = 0;
        return 0;
    }
    if (!state.api.attach(object, state.api.parent_service())) {
        state.api.object_release(object);
        state.api.queue_lock_free(state.queue_lock);
        state.queue_lock = 0;
        state.api.call_free(state.completion_call);
        state.completion_call = 0;
        return 0;
    }
    state.object = object; /* Retain our initial reference for the boot lifetime. */
    state.api.log("AppleHV MMC: attached own-meta=%p object=%p\n", state.meta, object);
    state.api.register_service(object, 0);
    state.phase = 2;
    state.api.log("AppleHV MMC: service registration requested\n");
    return 1;
}
