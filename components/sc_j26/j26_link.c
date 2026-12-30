/* j26_link.c - ESP-IDF 5.5.2 / NimBLE: pair two TWS ears while the phone link stays up */
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "j26_internal.h"
j26_transport_t j26_io;

bool j26_set_transport(const j26_transport_t *t)
{
    if (j26_io.ready || !t || !t->connected || !t->disconnected || !t->ready ||
        !t->record || !t->play_start || !t->play_write || !t->play_finish) return false;
    j26_io = *t;
    return true;
}

#define J26_TMO_MS   6000
#define J26_ITVL_MIN 12
#define J26_ITVL_MAX 16
#define J26_SUPSV    400

typedef struct {
    ble_addr_t addr;
    uint16_t  handle;
    volatile bool up;    /* link established */
    volatile bool done;  /* connect event seen */
} j26_ear_t;

static struct {
    SemaphoreHandle_t ev;
    j26_ear_t ear[2];
    uint8_t own;
    volatile bool ready;
} j26;

static int gap_cb(struct ble_gap_event *e,void *arg)
{
    j26_ear_t *ear=arg;
    if(e->type==BLE_GAP_EVENT_CONNECT) {
        if(!e->connect.status) {
            ear->handle=e->connect.conn_handle;
            ear->up=true;
            j26_io.connected(ear->handle);
        }
        ear->done=true;
        xSemaphoreGive(j26.ev);
    } else if(e->type==BLE_GAP_EVENT_DISCONNECT) {
        if (!ear->up || ear->handle != e->disconnect.conn.conn_handle) return 0;
        ear->up=false;
        j26_remote_mic(false);
        bool was_ready=j26.ready;
        j26.ready=false;
        if (was_ready) {
            for(int i=0;i<2;i++) if(j26.ear[i].up)
                ble_gap_terminate(j26.ear[i].handle,BLE_ERR_REM_USER_CONN_TERM);
        }
        j26_io.disconnected(e->disconnect.conn.conn_handle);
        xSemaphoreGive(j26.ev);
    }
    return 0;
}

void j26_disconnect(void)
{
    j26.ready = false;
    j26_remote_mic(false);
    for (int i = 0; i < 2; i++) {
        if (j26.ear[i].up) {
            ble_gap_terminate(j26.ear[i].handle, BLE_ERR_REM_USER_CONN_TERM);
        }
    }
}

static bool j26_run(void)
{
    for (int i = 0; i < 2; i++) {          /* sequential: left then right */
        if (ble_gap_connect(j26.own, &j26.ear[i].addr, J26_TMO_MS, NULL, gap_cb, &j26.ear[i]) != 0)
            return false;
        TickType_t dl = xTaskGetTickCount() + pdMS_TO_TICKS(J26_TMO_MS + 1500);
        while (!j26.ear[i].done) {
            if ((int)(xTaskGetTickCount() - dl) >= 0) {
                ble_gap_conn_cancel();
                return false;
            }              /* timeout */
            xSemaphoreTake(j26.ev, pdMS_TO_TICKS(500));
        }
        if (!j26.ear[i].up)
            return false;                  /* connect status != 0 */
        struct ble_gap_upd_params p = {
            .itvl_min = J26_ITVL_MIN, .itvl_max = J26_ITVL_MAX,
            .latency = 0, .supervision_timeout = J26_SUPSV,
            .min_ce_len = 0, .max_ce_len = 0
        };
        ble_gap_update_params(j26.ear[i].handle, &p);
    }
    /* same-pair verification comes from the audio stack, not from this module */
    for (int i=0; i<100; ++i) {
        if (!j26.ear[0].up || !j26.ear[1].up) return false;
        if (j26_io.ready()) return true;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    return false;
}

bool j26_pair(const ble_addr_t ears[2])
{
    if (!ears || !j26_io.ready || j26.ear[0].up || j26.ear[1].up) return false;
    if (ble_hs_id_infer_auto(0, &j26.own) != 0) return false;
    if (!j26.ev) j26.ev = xSemaphoreCreateBinary();
    if (!j26.ev) return false;
    memset(j26.ear, 0, sizeof(j26.ear));
    j26.ear[0].addr = ears[0];
    j26.ear[1].addr = ears[1];
    j26.ready = j26_run();
    if (!j26_ready()) j26_disconnect();
    return j26.ready;
}

bool j26_ready(void)
{
    return j26.ready && j26.ear[0].up && j26.ear[1].up && j26_io.ready();
}
