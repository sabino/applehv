/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_XNU_AUDIO_SERVICE_H
#define APPLEHV_PINEPHONE_XNU_AUDIO_SERVICE_H

#include <stdint.h>

/*
 * Experimental 4A102 IOAudio2 publication boundary. Kernel calls and object
 * construction are provided by an integrating shim; this unit publishes a
 * PCM buffer but deliberately does not provide playback or a timed sink.
 */
typedef struct {
    void *context;

    int (*log)(const char *format, ...);
    void (*panic)(const char *message);

    int (*parent_start)(void *context, void *self, void *provider);
    void *(*allocate_audio_device)(void *context);
    int (*initialize_audio_device)(void *context, void *device);

    void *(*allocate_pcm_descriptor)(void *context, uint32_t options,
                                     uint32_t bytes, uint32_t alignment);
    uint8_t *(*map_pcm_descriptor)(void *context, void *descriptor);
    void (*retain_object)(void *context, void *object);
    void (*release_object)(void *context, void *object);

    /* The binding supplies the legacy 64-bit sample-rate pair as low=0,
     * high=sample_rate, followed by channels, valid/container bits and float. */
    void *(*create_audio_format)(void *context, uint32_t sample_rate,
                                 uint32_t channels, uint32_t valid_bits,
                                 uint32_t container_bits, uint32_t is_float);
    void *(*create_audio_stream)(void *context, uint32_t stream_id,
                                 uint32_t starting_channel, void *format,
                                 void *available_formats);
    void *(*create_array)(void *context, uint32_t capacity);
    int (*array_append)(void *context, void *array, void *object);

    int (*set_object_property)(void *context, void *object, const char *key,
                               void *value);
    int (*set_string_property)(void *context, void *object, const char *key,
                               const char *value);
    int (*set_number_property)(void *context, void *object, const char *key,
                               uint32_t low, uint32_t high, uint32_t bits);
    int (*attach_audio_device)(void *context, void *device, void *parent);
    int (*start_audio_device)(void *context, void *device, void *parent);
    void (*stop_audio_device)(void *context, void *device);
    void (*free_audio_device)(void *context, void *device);

    uint32_t pcm_bytes;
    uint32_t pcm_alignment;
    uint32_t pcm_options;
    uint32_t sample_rate;
    uint32_t channel_count;
    uint32_t sample_valid_bits;
    uint32_t sample_container_bits;
    uint32_t sample_is_float;
    uint32_t audio_stream_id;
    uint32_t audio_starting_channel;
    uint32_t io_buffer_frames;
    uint32_t output_safety_frames;
    uint32_t output_latency_frames;
    uint32_t unsupported_status;
    uint32_t invalid_argument_status;
} AhvAudioServiceBindings;

/* Supplied by the integrating kernel-specific unit. */
extern const AhvAudioServiceBindings ahv_audio_service_bindings;

/* Legacy Thumb entry points, receiving standard r0-r3 callback arguments. */
int native_audio_parent_start(void *self, void *provider);
int native_audio_play(void *self);
void native_audio_stop(void *self);
int native_audio_memory(void *self, uint32_t stream_id, uint32_t *options,
                        void **memory);
void native_audio_free(void *self);

#endif
