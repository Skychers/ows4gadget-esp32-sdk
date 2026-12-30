#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "j26_internal.h"

#define J26_MIC_CAP_SAMPLES     4096u   /* ring depth: 256 ms @ 16 kHz mono   */
#define J26_READ_CHUNK_SAMPLES  320u    /* 20 ms @ 16 kHz                     */
#define J26_READ_TIMEOUT_MS     60u     /* read budget                       */

/* ------------------------------------------------------------------ state */

static int16_t     s_mic_ring[J26_MIC_CAP_SAMPLES];
static uint32_t     s_mic_head;        /* producer cursor (monotonic)        */
static uint32_t     s_mic_tail;        /* consumer cursor (monotonic)        */
static portMUX_TYPE s_mic_mux = portMUX_INITIALIZER_UNLOCKED;

static StaticSemaphore_t s_mic_sem_buf;
static SemaphoreHandle_t s_mic_sem;    /* counting(1,0): wake the reader     */

static volatile bool s_ptt_armed;      /* physical PTT held right now        */
static volatile bool s_mic_active;     /* recording requested                */

static bool         s_play_started;    /* remote playback session open       */
static TaskHandle_t s_play_owner;      /* single owner task of the play path */

/* ---------------------------------------------------------------- helpers */

static void j26_mic_discard(void)
{
    portENTER_CRITICAL(&s_mic_mux);
    s_mic_tail = s_mic_head;           /* drop pending audio, keep cursors   */
    portEXIT_CRITICAL(&s_mic_mux);
}

static SemaphoreHandle_t j26_mic_sem(void)
{
    if (s_mic_sem == NULL) {
        /* static allocation: no heap, safe to create before/after scheduler */
        s_mic_sem = xSemaphoreCreateCountingStatic(1, 0, &s_mic_sem_buf);
    }
    return s_mic_sem;
}

/* --------------------------------------------------------------- public API */

// A physical earbud press was already acknowledged by the vendor transport.
void j26_remote_mic(bool on) {
    s_ptt_armed=false;
    s_mic_active=false;
    j26_mic_discard();
    if (on && j26_ready()) {
        (void)j26_mic_sem();
        s_mic_active=true;
        s_ptt_armed=true;
    }
}

bool j26_begin_mic(void)
{
    j26_mic_discard();                 /* reset PCM buffer: no stale samples  */
    (void)j26_mic_sem();               /* wake primitive ready before capture */
    s_ptt_armed = false;
    s_mic_active = false;

    if (!j26_ready() || j26_io.record(true) != 0) {
        return false;
    }
    s_ptt_armed = true;
    s_mic_active = true;
    return true;
}

void j26_end_mic(void)
{
    s_ptt_armed=false;
    s_mic_active = false;
    if (j26_io.record) (void)j26_io.record(false);
    j26_mic_discard();                 /* no stale audio into the next take */
}

/* Vendor task -> router. Non-blocking; keeps only the newest audio on overflow. */
void j26_push_pcm(const int16_t *pcm, size_t frames)
{
    if (pcm == NULL || frames == 0) {
        return;
    }
    if (!s_ptt_armed || !s_mic_active) {                /* PTT not held: discard              */
        return;
    }

    if (frames > J26_MIC_CAP_SAMPLES) {
        pcm += (frames - J26_MIC_CAP_SAMPLES);
        frames = J26_MIC_CAP_SAMPLES;
    }

    portENTER_CRITICAL(&s_mic_mux);
    if (!s_ptt_armed || !s_mic_active) {
        portEXIT_CRITICAL(&s_mic_mux);
        return;
    }
    for (size_t i = 0; i < frames; i++) {
        if (s_mic_head - s_mic_tail >= J26_MIC_CAP_SAMPLES) {
            s_mic_tail++;              /* drop oldest: bound latency         */
        }
        s_mic_ring[s_mic_head % J26_MIC_CAP_SAMPLES] = pcm[i];
        s_mic_head++;
    }
    portEXIT_CRITICAL(&s_mic_mux);

    if (s_mic_sem != NULL) {
        (void)xSemaphoreGive(s_mic_sem);   /* wake reader, never blocks       */
    }
}

/* Returns true for any well-formed call; *count = 0 on timeout (not an error). */
bool j26_read(int16_t *samples, size_t capacity, size_t *count)
{
    if (samples == NULL || count == NULL || capacity < J26_READ_CHUNK_SAMPLES || !j26_ready()) {
        return false;
    }
    *count = 0;

    SemaphoreHandle_t sem = j26_mic_sem();

    TickType_t start  = xTaskGetTickCount();
    TickType_t budget = pdMS_TO_TICKS(J26_READ_TIMEOUT_MS);
    if (budget == 0) {
        budget = 1;
    }

    for (;;) {
        size_t n = 0;
        portENTER_CRITICAL(&s_mic_mux);
        while (n < J26_READ_CHUNK_SAMPLES && s_mic_tail != s_mic_head) {
            samples[n++] = s_mic_ring[s_mic_tail % J26_MIC_CAP_SAMPLES];
            s_mic_tail++;
        }
        portEXIT_CRITICAL(&s_mic_mux);

        if (n > 0) {
            *count = n;
            return true;               /* delivered up to 320 samples        */
        }

        TickType_t elapsed = xTaskGetTickCount() - start;
        if (elapsed >= budget) {
            *count = 0;                /* timeout: no stale samples returned */
            return true;
        }

        if (sem != NULL) {
            (void)xSemaphoreTake(sem, budget - elapsed);
        } else {
            vTaskDelay(1);
        }
    }
}

/* Single-task play path: start once, then write; 0 == success. */
bool j26_play(const int16_t *pcm, size_t n)
{
    if (pcm == NULL || n == 0 || !j26_ready()) {
        return false;
    }

    TaskHandle_t self = xTaskGetCurrentTaskHandle();
    if (s_play_owner == NULL) {
        s_play_owner = self;
    } else if (s_play_owner != self) {
        return false;                  /* play calls must come from one task */
    }

    if (!s_play_started) {
        if (j26_io.play_start() != 0) {
            s_play_owner = NULL;
            return false;
        }
        s_play_started = true;
    }

    return j26_io.play_write(pcm, n) == 0;
}

void j26_finish(void)
{
    if (!s_play_started) {
        return;
    }
    s_play_started = false;
    s_play_owner = NULL;
    j26_io.play_finish();
}
