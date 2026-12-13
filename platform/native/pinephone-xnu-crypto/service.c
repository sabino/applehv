/* SPDX-License-Identifier: MIT */
#include "service.h"

#define OBJECT_TABLE_WORDS (AHV_AES_OBJECT_TABLE_BYTES / 4u)
#define META_TABLE_WORDS (AHV_AES_META_TABLE_BYTES / 4u)
#define META_WORDS (AHV_AES_META_BYTES / 4u)
#define QUANTUM_BYTES 4096u
#define IO_ERROR ((int32_t)0xe00002bcu)
#define BAD_ARGUMENT ((int32_t)0xe00002c2u)
#define UNAVAILABLE_KEY ((int32_t)0xe00002c1u)
#define DEFERRED ((int32_t)0xe00002d0u)

_Static_assert(sizeof(uintptr_t) == 4, "legacy IOAES requires AArch32 pointers");

/* Field offsets are part of the selected command ABI, not a C struct cast. */
typedef void AhvAesCommand;
#define FIELD(command, name) \
    (*ahv_aes_command_field(&state.layout, command, AHV_AES_COMMAND_##name))
#define POINTER(command, type, name) ((type)(uintptr_t)FIELD(command, name))

static struct {
    AhvAesServiceBindings api;
    AhvAesServiceLayout layout;
    uintptr_t meta[META_WORDS];
    uintptr_t meta_table[META_TABLE_WORDS];
    uintptr_t object_table[OBJECT_TABLE_WORDS];
    void *object;
    void *parent;
    void *call;
    AhvAesCommand *pending;
    AhvAesCommand *current;
    uint8_t iv[AHV_AES_BLOCK_BYTES];
    unsigned phase;
    unsigned requests;
    unsigned failures;
} state __attribute__((section(".data"))) = {0};

static const char class_name[] = "AppleHVSoftwareAES";

void *ahv_aes_service_instance(void)
{
    return state.phase == 2 ? state.object : 0;
}

#define ENTRY(name) extern void ahv_aes_service_##name##_entry(void)
ENTRY(bootstrap); ENTRY(alloc); ENTRY(meta_destruct); ENTRY(destruct);
ENTRY(delete); ENTRY(get_meta); ENTRY(start); ENTRY(async); ENTRY(sync);
ENTRY(schedule); ENTRY(deliver);
#undef ENTRY

void *ahv_aes_service_get_meta(void *object)
{
    (void)object;
    return state.meta;
}

void *ahv_aes_service_alloc(void *meta)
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

void ahv_aes_service_meta_destruct(void *meta)
{
    *(uintptr_t **)meta = state.meta_table;
    state.api.meta_destruct(meta);
}

void ahv_aes_service_destruct(void *object)
{
    *(uintptr_t **)object = state.object_table;
    state.api.object_destruct(object);
}

void ahv_aes_service_delete(void *object)
{
    ahv_aes_service_destruct(object);
    state.api.object_delete(object, state.layout.object_bytes);
}

/* IOAES base start owns SecureRootCallBack, command gate/pool, and publication. */
int ahv_aes_service_start(void *object, void *parent)
{
    if (object != state.object || parent != state.parent || state.phase != 1)
        return 0;
    uint32_t *words = object;
    words[state.layout.sync_limit_offset / 4u] = QUANTUM_BYTES;
    words[state.layout.max_bytes_offset / 4u] = AHV_AES_MAX_BYTES;
    /* CPU descriptor copies impose no physical DMA alignment requirement. */
    if (state.layout.physical_alignment_offset)
        words[state.layout.physical_alignment_offset / 4u] = 1u;
    int started = state.api.base_start(object, parent);
    state.api.log("AppleHV AES: base start=%u, fused keys unavailable\n",
                  (unsigned)!!started);
    return started;
}

typedef uint32_t (*read_bytes_fn)(void *, uint32_t, void *, uint32_t);
typedef uint32_t (*write_bytes_fn)(void *, uint32_t, const void *, uint32_t);

static uint32_t read_bytes(void *descriptor, uint32_t offset, void *bytes,
                           uint32_t count)
{
    const uintptr_t *vtable = *(const uintptr_t *const *)descriptor;
    return ((read_bytes_fn)vtable[state.layout.descriptor_read_slot / 4u])(descriptor, offset, bytes, count);
}

static uint32_t write_bytes(void *descriptor, uint32_t offset,
                            const void *bytes, uint32_t count)
{
    const uintptr_t *vtable = *(const uintptr_t *const *)descriptor;
    return ((write_bytes_fn)vtable[state.layout.descriptor_write_slot / 4u])(descriptor, offset, bytes, count);
}

static void copy_bytes(uint8_t *destination, const uint8_t *source,
                       uint32_t count)
{
    for (uint32_t i = 0; i < count; ++i) destination[i] = source[i];
}

static int32_t status_for(AhvAesStatus result)
{
    if (result == AHV_AES_OK) return 0;
    if (result == AHV_AES_UNAVAILABLE_KEY) return UNAVAILABLE_KEY;
    return BAD_ARGUMENT;
}

static int32_t validate(AhvAesCommand *command, uint32_t count)
{
    if (!command || !POINTER(command, void *, INPUT) || !POINTER(command, void *, OUTPUT) || !POINTER(command, const uint8_t *, IV) ||
        !POINTER(command, const uint32_t *, KEY_SPEC) || FIELD(command, BYTES) == 0 ||
        FIELD(command, BYTES) > AHV_AES_MAX_BYTES || FIELD(command, DECRYPT) > 1 ||
        count == 0 || count > QUANTUM_BYTES || (count & 15u) ||
        FIELD(command, COMPLETED) > FIELD(command, BYTES) ||
        count > FIELD(command, BYTES) - FIELD(command, COMPLETED) ||
        FIELD(command, INPUT_OFFSET) > UINT32_MAX - FIELD(command, COMPLETED) - count ||
        FIELD(command, OUTPUT_OFFSET) > UINT32_MAX - FIELD(command, COMPLETED) - count)
        return BAD_ARGUMENT;
    const uint32_t selector = POINTER(command, const uint32_t *, KEY_SPEC)[9];
    if (selector != 0) {
        state.api.log("AppleHV AES: unavailable key selector=%u\n", selector);
        return UNAVAILABLE_KEY;
    }
    return 0;
}

static int32_t perform(AhvAesCommand *command, uint32_t count,
                       uint8_t iv[AHV_AES_BLOCK_BYTES], unsigned first_quantum)
{
    int32_t result = validate(command, count);
    if (result) return result;
    if (first_quantum)
        copy_bytes(iv, POINTER(command, const uint8_t *, IV), AHV_AES_BLOCK_BYTES);
    uint8_t input[AHV_AES_BLOCK_BYTES], output[AHV_AES_BLOCK_BYTES];
    uint32_t key_bits = POINTER(command, const uint32_t *, KEY_SPEC)[0];
    for (uint32_t offset = 0; offset < count; offset += AHV_AES_BLOCK_BYTES) {
        uint32_t in_at = FIELD(command, INPUT_OFFSET) + FIELD(command, COMPLETED) + offset;
        uint32_t out_at = FIELD(command, OUTPUT_OFFSET) + FIELD(command, COMPLETED) + offset;
        uint32_t copied = read_bytes(POINTER(command, void *, INPUT), in_at, input, AHV_AES_BLOCK_BYTES);
        if (copied != AHV_AES_BLOCK_BYTES) {
            state.api.log("AppleHV AES: short read copied=%u offset=%u completed=%u\n",
                          copied, in_at, FIELD(command, COMPLETED));
            return IO_ERROR;
        }
        AhvAesRequest request = {
            input, output, AHV_AES_BLOCK_BYTES,
            (const uint8_t *)(POINTER(command, const uint32_t *, KEY_SPEC) + 1), key_bits, 0,
            FIELD(command, DECRYPT), iv
        };
        result = status_for(ahv_aes_cbc(&state.api.aes, &request));
        if (result) return result;
        copied = write_bytes(POINTER(command, void *, OUTPUT), out_at, output, AHV_AES_BLOCK_BYTES);
        if (copied != AHV_AES_BLOCK_BYTES) {
            state.api.log("AppleHV AES: short write copied=%u offset=%u completed=%u\n",
                          copied, out_at, FIELD(command, COMPLETED));
            return IO_ERROR;
        }
    }
    return 0;
}

/* Base +0x360 contract: caller completes prepared descriptors and recycles. */
int32_t ahv_aes_service_sync(void *object, AhvAesCommand *command)
{
    /* SecureRoot key setup can enter this method during base_start itself. */
    if (object != state.object || state.phase == 0 || !command)
        return BAD_ARGUMENT;
    if (FIELD(command, BYTES) > QUANTUM_BYTES) {
        int32_t result = validate(command, QUANTUM_BYTES);
        if (result) return result;
        /* The inherited scheduler selects 4 KiB quanta and owns completion. */
        return DEFERRED;
    }
    ++state.requests;
    /* A synchronous request owns its IV on this stack; it can coexist with
     * a deferred command without touching the latter's chaining state. */
    uint8_t iv[AHV_AES_BLOCK_BYTES];
    int32_t result = perform(command, FIELD(command, BYTES), iv, 1);
    if (result) ++state.failures;
    state.api.log("AppleHV AES: sync request=%u bytes=%u status=%x\n",
                  state.requests, FIELD(command, BYTES), (unsigned)result);
    return result;
}

/* Base start captures virtual +0x368 as its command gate action. Clamp the
 * command quantum there, then retain the inherited queue and sleep policy. */
int32_t ahv_aes_service_schedule(void *object, AhvAesCommand *command)
{
    if (object != state.object || state.phase == 0 || !command ||
        FIELD(command, QUANTUM_MAX) == 0)
        return BAD_ARGUMENT;
    if (FIELD(command, QUANTUM_MAX) > QUANTUM_BYTES)
        FIELD(command, QUANTUM_MAX) = QUANTUM_BYTES;
    typedef int32_t (*schedule_fn)(void *, AhvAesCommand *);
    return ((schedule_fn)state.api.object_vtable[state.layout.object_slots[AHV_AES_SLOT_SCHEDULE] / 4u])(object, command);
}

/* Base +0x358 contract: defer progress to avoid recursive queue dispatch. */
void ahv_aes_service_async(void *object, AhvAesCommand *command)
{
    if (object != state.object || !command || !state.call || state.pending) {
        state.api.panic("AppleHV AES: invalid async command state");
        return;
    }
    state.pending = command;
    if (state.api.call_enter(state.call))
        state.api.panic("AppleHV AES: duplicate completion call");
}

void ahv_aes_service_deliver(void *context, void *unused)
{
    (void)context; (void)unused;
    AhvAesCommand *command = state.pending;
    state.pending = 0;
    if (!command || !state.object) {
        state.api.panic("AppleHV AES: missing deferred command");
        return;
    }
    ++state.requests;
    unsigned first_quantum = state.current != command;
    state.current = command;
    int32_t result = perform(command, FIELD(command, QUANTUM), state.iv,
                             first_quantum);
    FIELD(command, STATUS) = result;
    if (result) {
        ++state.failures;
        FIELD(command, QUANTUM) = 0; /* Do not report failed bytes as completed. */
    }
    if (result || FIELD(command, COMPLETED) + FIELD(command, QUANTUM) >= FIELD(command, BYTES))
        state.current = 0;
    state.api.log("AppleHV AES: async quantum=%u bytes=%u status=%x\n",
                  state.requests, FIELD(command, QUANTUM), (unsigned)result);
    typedef void (*progress_fn)(void *, AhvAesCommand *);
    ((progress_fn)state.api.object_vtable[state.layout.progress_slot / 4u])(state.object, command);
}

int ahv_aes_service_bootstrap(const AhvAesServiceBindings *bindings)
{
    return ahv_aes_service_bootstrap_with_layout(bindings, &ahv_aes_legacy_layout);
}

int ahv_aes_service_bootstrap_with_layout(const AhvAesServiceBindings *bindings,
                                         const AhvAesServiceLayout *layout)
{
    if (state.phase || !bindings || !ahv_aes_service_layout_valid(layout) ||
        !bindings->object_vtable ||
        !bindings->meta_vtable || !bindings->parent_meta ||
        !bindings->pre_load || !bindings->post_load ||
        !bindings->meta_construct || !bindings->meta_destruct ||
        !bindings->meta_lookup || !bindings->instance_constructed ||
        !bindings->object_alloc || !bindings->object_delete ||
        !bindings->object_construct || !bindings->object_destruct ||
        !bindings->object_init || !bindings->object_release ||
        !bindings->parent_service || !bindings->attach ||
        !bindings->base_start || !bindings->call_allocate ||
        !bindings->call_enter || !bindings->call_free ||
        !bindings->log || !bindings->panic ||
        !bindings->aes.encrypt_key || !bindings->aes.decrypt_key ||
        !bindings->aes.encrypt_cbc || !bindings->aes.decrypt_cbc) return 0;
    const uint8_t *source = (const uint8_t *)bindings;
    volatile uint8_t *destination = (volatile uint8_t *)&state.api;
    for (unsigned i = 0; i < sizeof(state.api); ++i) destination[i] = source[i];
    source = (const uint8_t *)layout;
    destination = (volatile uint8_t *)&state.layout;
    for (unsigned i = 0; i < sizeof(state.layout); ++i) destination[i] = source[i];
    if (state.api.meta_lookup("IOAESAccelerator") != state.api.parent_meta) {
        state.api.log("AppleHV AES: base IOAESAccelerator is unavailable\n");
        return 0;
    }
    state.phase = 1;
#define METHOD(slot, name) [AHV_AES_SLOT_##slot] = (uintptr_t)ahv_aes_service_##name##_entry
    static const uint32_t object_methods[AHV_AES_SLOT_COUNT] = {
        METHOD(DESTRUCT, destruct), METHOD(DELETE, delete), METHOD(GET_META, get_meta),
        METHOD(START, start), METHOD(ASYNC, async), METHOD(SYNC, sync), METHOD(SCHEDULE, schedule)
    };
#undef METHOD
    static const uint32_t meta_methods[AHV_AES_META_SLOT_COUNT] = {
        [AHV_AES_META_DESTRUCT] = (uintptr_t)ahv_aes_service_meta_destruct_entry,
        [AHV_AES_META_DELETE] = (uintptr_t)ahv_aes_service_meta_destruct_entry,
        [AHV_AES_META_ALLOC] = (uintptr_t)ahv_aes_service_alloc_entry
    };
    if (!ahv_aes_service_prepare_tables(&state.layout,
            state.api.object_vtable, state.api.meta_vtable,
            state.object_table, OBJECT_TABLE_WORDS, state.meta_table, META_TABLE_WORDS,
            object_methods, meta_methods)) return 0;
    void *handle = state.api.pre_load("org.applehv.SoftwareAES");
    if (!handle) return 0;
    state.api.meta_construct(state.meta, class_name, state.api.parent_meta,
                             state.layout.object_bytes);
    state.meta[0] = (uintptr_t)state.meta_table;
    if (state.api.post_load(handle) ||
        state.api.meta_lookup(class_name) != state.meta ||
        state.meta[state.layout.meta_parent_offset / 4u] != (uintptr_t)state.api.parent_meta) return 0;
    state.call = state.api.call_allocate(ahv_aes_service_deliver_entry, 0);
    if (!state.call) return 0;
    void *object = ahv_aes_service_alloc(state.meta);
    if (!object) {
        state.api.call_free(state.call);
        state.call = 0;
        return 0;
    }
    if (((void *(*)(void *))state.object_table[state.layout.object_slots[AHV_AES_SLOT_GET_META] / 4u])(object) !=
        state.meta || state.meta[state.layout.meta_count_offset / 4u] != 1) {
        state.api.panic("AppleHV AES: incorrect class identity");
        return 0;
    }
    if (!state.api.object_init(object, 0)) {
        state.api.object_release(object);
        return 0;
    }
    void *parent = state.api.parent_service();
    if (!parent || !state.api.attach(object, parent)) {
        state.api.object_release(object);
        return 0;
    }
    state.object = object; /* Retain the initial reference for the boot life. */
    state.parent = parent;
    if (!ahv_aes_service_start(object, parent)) return 0;
    state.phase = 2;
    state.api.log("AppleHV AES: service started with explicit keys only\n");
    return 1;
}
