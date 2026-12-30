/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

// Applications supply a compatible transport. Callbacks run on the
// NimBLE host task for link events and application tasks for PCM.
typedef struct {
    void (*connected)(uint16_t handle);
    void (*disconnected)(uint16_t handle);
    bool (*ready)(void); // true only after verifying both ears and audio
    int (*record)(bool start);
    int (*play_start)(void);
    int (*play_write)(const int16_t *pcm, size_t samples);
    void (*play_finish)(void);
} j26_transport_t;

// Register once before use. The table is copied. Discovery works without it.
bool j26_set_transport(const j26_transport_t *transport);
// Blocking calls for a single control task after NimBLE sync.
// Free the returned object with cJSON_Delete. NULL means a scan error.
cJSON *j26_scan(void);
bool j26_select(const char *device_id);
bool j26_ready(void);
void j26_disconnect(void);

// 16 kHz mono signed PCM16. PTT is explicit, no always-on capture.
bool j26_begin_mic(void);
void j26_end_mic(void);
void j26_remote_mic(bool pressed);
void j26_push_pcm(const int16_t *pcm, size_t samples);
bool j26_read(int16_t *pcm, size_t capacity, size_t *count);
bool j26_play(const int16_t *pcm, size_t samples);
void j26_finish(void);
#ifdef __cplusplus
}
#endif
