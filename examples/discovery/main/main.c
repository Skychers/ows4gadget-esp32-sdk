#include "sc_j26.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static TaskHandle_t controller;
static void sync_ready(void) { xTaskNotifyGive(controller); }
static void host(void *arg) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void app_main(void) {
    // Never erase an existing NVS partition automatically.
    ESP_ERROR_CHECK(nvs_flash_init());
    controller = xTaskGetCurrentTaskHandle();
    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sync_cb = sync_ready;
    nimble_port_freertos_init(host);
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        cJSON *r = j26_scan();
        const char *state = cJSON_GetStringValue(cJSON_GetObjectItem(r, "scan_state"));
        int count = cJSON_GetArraySize(cJSON_GetObjectItem(r, "devices"));
        ESP_LOGI("discovery", "state=%s pairs=%d", state ? state : "error", count);
        cJSON_Delete(r);
    }
}
