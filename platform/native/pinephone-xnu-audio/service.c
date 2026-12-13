/* SPDX-License-Identifier: MIT
 * Experimental original IOAudio2 output publication for XNU 4A102.
 * This publishes PCM memory but deliberately has no playback sink.
 */
#include "service.h"

#define WORD(object, offset) \
    (*(uint32_t *)((uint8_t *)(object) + (offset)))

enum {
    AUDIO_DEVICE_VTABLE_BYTES = 0x390,
    AUDIO_DEVICE_INIT_SLOT = 0x6c,
    AUDIO_DEVICE_START_SLOT = 0x350,
    AUDIO_DEVICE_STOP_SLOT = 0x354,
    AUDIO_DEVICE_MEMORY_SLOT = 0x388,
    AUDIO_DEVICE_FREE_SLOT = 0x50,
};

static void *audio_device;
static void *pcm_descriptor;
static uint32_t audio_device_vtable[AUDIO_DEVICE_VTABLE_BYTES / 4];

static const AhvAudioServiceBindings *bindings(void)
{
    return &ahv_audio_service_bindings;
}

static __attribute__((noreturn)) void fail(const char *message)
{
    const AhvAudioServiceBindings *b = bindings();
    if (b->panic != 0) {
        b->panic(message);
    }
    for (;;) {
        __asm__ volatile("" ::: "memory");
    }
}

static int bindings_are_complete(void)
{
    const AhvAudioServiceBindings *b = bindings();
    return b->log != 0 && b->panic != 0 && b->parent_start != 0 &&
           b->allocate_audio_device != 0 &&
           b->initialize_audio_device != 0 &&
           b->allocate_pcm_descriptor != 0 &&
           b->map_pcm_descriptor != 0 && b->retain_object != 0 &&
           b->release_object != 0 && b->create_audio_format != 0 &&
           b->create_audio_stream != 0 && b->create_array != 0 &&
           b->array_append != 0 && b->set_object_property != 0 &&
           b->set_string_property != 0 && b->set_number_property != 0 &&
           b->attach_audio_device != 0 && b->start_audio_device != 0 &&
           b->stop_audio_device != 0 && b->free_audio_device != 0 &&
           b->pcm_bytes != 0 && b->pcm_alignment != 0 &&
           b->pcm_options != 0 &&
           b->sample_rate != 0 && b->channel_count != 0 &&
           b->sample_valid_bits != 0 && b->sample_container_bits != 0 &&
           b->audio_stream_id != 0 && b->io_buffer_frames != 0;
}

int ahv_audio_service_parent_start_body(void *self, void *provider)
{
    const AhvAudioServiceBindings *b = bindings();
    void *format;
    void *stream;
    void *streams;
    void *controls;
    uint32_t *old_vtable;
    int ok;

    if (!bindings_are_complete()) {
        fail("AppleHV audio: incomplete binding table");
    }
    if (audio_device != 0) {
        fail("AppleHV audio: duplicate provider");
    }
    if (!b->parent_start(b->context, self, provider)) {
        return 0;
    }

    audio_device = b->allocate_audio_device(b->context);
    if (audio_device == 0) {
        fail("AppleHV audio: object allocation");
    }
    old_vtable = (uint32_t *)(uintptr_t)WORD(audio_device, 0);
    for (uint32_t i = 0; i < AUDIO_DEVICE_VTABLE_BYTES / 4; ++i) {
        audio_device_vtable[i] = old_vtable[i];
    }
    audio_device_vtable[AUDIO_DEVICE_START_SLOT / 4] =
        (uintptr_t)native_audio_play;
    audio_device_vtable[AUDIO_DEVICE_STOP_SLOT / 4] =
        (uintptr_t)native_audio_stop;
    audio_device_vtable[AUDIO_DEVICE_MEMORY_SLOT / 4] =
        (uintptr_t)native_audio_memory;
    audio_device_vtable[AUDIO_DEVICE_FREE_SLOT / 4] =
        (uintptr_t)native_audio_free;
    WORD(audio_device, 0) = (uintptr_t)audio_device_vtable;
    if (!b->initialize_audio_device(b->context, audio_device)) {
        fail("AppleHV audio: IOAudio2 initialization");
    }

    pcm_descriptor = b->allocate_pcm_descriptor(
        b->context, b->pcm_options, b->pcm_bytes, b->pcm_alignment);
    if (pcm_descriptor == 0) {
        fail("AppleHV audio: PCM allocation");
    }
    uint8_t *pcm_bytes = b->map_pcm_descriptor(b->context, pcm_descriptor);
    if (pcm_bytes == 0) {
        fail("AppleHV audio: PCM mapping");
    }
    for (uint32_t i = 0; i < b->pcm_bytes; ++i) {
        pcm_bytes[i] = 0;
    }

    format = b->create_audio_format(
        b->context, b->sample_rate, b->channel_count, b->sample_valid_bits,
        b->sample_container_bits, b->sample_is_float);
    if (format == 0) {
        fail("AppleHV audio: format allocation");
    }
    stream = b->create_audio_stream(b->context, b->audio_stream_id,
                                    b->audio_starting_channel, format, 0);
    if (stream == 0) {
        b->release_object(b->context, format);
        fail("AppleHV audio: stream allocation");
    }
    b->release_object(b->context, format);

    streams = b->create_array(b->context, 1);
    controls = b->create_array(b->context, 1);
    if (streams == 0 || controls == 0) {
        if (streams != 0) {
            b->release_object(b->context, streams);
        }
        if (controls != 0) {
            b->release_object(b->context, controls);
        }
        b->release_object(b->context, stream);
        fail("AppleHV audio: array allocation");
    }
    if (!b->array_append(b->context, streams, stream)) {
        b->release_object(b->context, streams);
        b->release_object(b->context, controls);
        b->release_object(b->context, stream);
        fail("AppleHV audio: stream list append");
    }
    b->release_object(b->context, stream);

    ok = b->set_object_property(b->context, audio_device,
                                "output streams", streams) &&
         b->set_object_property(b->context, audio_device, "controls",
                                controls) &&
         b->set_string_property(b->context, audio_device, "device name",
                                "WM8758 Output Device audio0") &&
         b->set_string_property(b->context, audio_device, "device UID",
                                "AppleHV.NativePCM.Output") &&
         b->set_string_property(b->context, audio_device,
                                "device manufacturer", "AppleHV") &&
         b->set_string_property(
             b->context, audio_device, "AppleHV backend",
             "Unbound; stream start returns unsupported") &&
         b->set_number_property(b->context, audio_device, "sample rate", 0,
                                b->sample_rate, 64) &&
         b->set_number_property(b->context, audio_device,
                                "io buffer frame size", b->io_buffer_frames,
                                0, 32) &&
         b->set_number_property(b->context, audio_device,
                                "output safety offset",
                                b->output_safety_frames, 0, 32) &&
         b->set_number_property(b->context, audio_device, "output latency",
                                b->output_latency_frames, 0, 32);
    b->release_object(b->context, streams);
    b->release_object(b->context, controls);
    if (!ok) {
        fail("AppleHV audio: IOAudio2 properties");
    }

    if (!b->attach_audio_device(b->context, audio_device, self)) {
        fail("AppleHV audio: service attach");
    }
    if (!b->start_audio_device(b->context, audio_device, self)) {
        fail("AppleHV audio: family start");
    }
    b->log("AppleHV audio: published IOAudio2 output=%p PCM=%p bytes=%u; "
           "sink unavailable\n", audio_device, pcm_descriptor, b->pcm_bytes);
    return 1;
}

int ahv_audio_service_play_body(void *self)
{
    (void)self;
    bindings()->log("AppleHV audio: start rejected: sink unavailable\n");
    return (int)bindings()->unsupported_status;
}

void ahv_audio_service_stop_body(void *self)
{
    bindings()->stop_audio_device(bindings()->context, self);
}

int ahv_audio_service_memory_body(void *self, uint32_t stream_id,
                                  uint32_t *options, void **memory)
{
    const AhvAudioServiceBindings *b = bindings();
    if (self != audio_device || stream_id != b->audio_stream_id ||
        pcm_descriptor == 0 || options == 0 || memory == 0) {
        return (int)b->invalid_argument_status;
    }
    b->retain_object(b->context, pcm_descriptor);
    *options = 0x101;
    *memory = pcm_descriptor;
    b->log("AppleHV audio: map output stream=%u descriptor=%p\n", stream_id,
           pcm_descriptor);
    return 0;
}

void ahv_audio_service_free_body(void *self)
{
    const AhvAudioServiceBindings *b = bindings();
    if (self == audio_device) {
        if (pcm_descriptor != 0) {
            b->release_object(b->context, pcm_descriptor);
            pcm_descriptor = 0;
        }
        audio_device = 0;
    }
    b->free_audio_device(b->context, self);
}
