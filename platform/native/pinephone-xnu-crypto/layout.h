/* SPDX-License-Identifier: MIT
 * IOAES class and command geometry selected by exact kernel hash.
 */
#ifndef AHV_AES_SERVICE_LAYOUT_H
#define AHV_AES_SERVICE_LAYOUT_H
#include <stddef.h>
#include <stdint.h>

enum { AHV_AES_OBJECT_TABLE_BYTES = 0x400, AHV_AES_META_TABLE_BYTES = 0x50,
       AHV_AES_META_BYTES = 0x18 };
typedef enum {
    AHV_AES_SLOT_DESTRUCT, AHV_AES_SLOT_DELETE, AHV_AES_SLOT_GET_META,
    AHV_AES_SLOT_START, AHV_AES_SLOT_ASYNC, AHV_AES_SLOT_SYNC,
    AHV_AES_SLOT_SCHEDULE, AHV_AES_SLOT_COUNT
} AhvAesObjectSlot;
typedef enum {
    AHV_AES_META_DESTRUCT, AHV_AES_META_DELETE, AHV_AES_META_ALLOC,
    AHV_AES_META_SLOT_COUNT
} AhvAesMetaSlot;
typedef enum {
    AHV_AES_COMMAND_INPUT, AHV_AES_COMMAND_OUTPUT, AHV_AES_COMMAND_BYTES,
    AHV_AES_COMMAND_IV, AHV_AES_COMMAND_DECRYPT, AHV_AES_COMMAND_KEY_SPEC,
    AHV_AES_COMMAND_INPUT_OFFSET, AHV_AES_COMMAND_OUTPUT_OFFSET,
    AHV_AES_COMMAND_QUANTUM_MAX, AHV_AES_COMMAND_COMPLETED,
    AHV_AES_COMMAND_QUANTUM, AHV_AES_COMMAND_STATUS,
    AHV_AES_COMMAND_CALLBACK, AHV_AES_COMMAND_REFCON, AHV_AES_COMMAND_COUNT
} AhvAesCommandField;
typedef struct {
    uint32_t object_bytes, object_table_bytes, meta_bytes, meta_table_bytes;
    uint32_t meta_parent_offset, meta_count_offset;
    uint32_t object_slots[AHV_AES_SLOT_COUNT];
    uint32_t meta_slots[AHV_AES_META_SLOT_COUNT];
    uint32_t sync_limit_offset, max_bytes_offset;
    /* Zero means this ABI has no configurable physical-buffer alignment. */
    uint32_t physical_alignment_offset;
    uint32_t progress_slot, perform_slot;
    uint32_t descriptor_read_slot, descriptor_write_slot, descriptor_release_slot;
    uint32_t command_bytes, command_fields[AHV_AES_COMMAND_COUNT];
} AhvAesServiceLayout;

extern const AhvAesServiceLayout ahv_aes_legacy_layout;
int ahv_aes_service_layout_valid(const AhvAesServiceLayout *layout);
int ahv_aes_service_prepare_tables(const AhvAesServiceLayout *layout,
    const uint32_t *object_source, const uint32_t *meta_source,
    uint32_t *object_destination, size_t object_destination_words,
    uint32_t *meta_destination, size_t meta_destination_words,
    const uint32_t object_methods[AHV_AES_SLOT_COUNT],
    const uint32_t meta_methods[AHV_AES_META_SLOT_COUNT]);

/* Callers first validate the layout. Kernel-owned commands are word aligned. */
static inline uint32_t *ahv_aes_command_field(const AhvAesServiceLayout *layout,
    void *command, AhvAesCommandField field)
{
    return (uint32_t *)command + layout->command_fields[field] / 4u;
}
#endif
