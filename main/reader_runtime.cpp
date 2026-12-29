#include "reader_runtime.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "reader_application.hpp"
#include "reader_device.h"
#include "reader_input.h"
#include <new>
static const char *TAG = "reader";
struct Runtime {
    reader_board_config_t board;
    QueueHandle_t events, power;
};
static void yield_reader() {
    vTaskDelay(1);
}
static bool retry_storage(void *context) {
    return reader_device_remount(static_cast<reader_device_t *>(context)) == ESP_OK;
}
static void reader_task(void *arg) {
    auto *r = static_cast<Runtime *>(arg);
    reader_device_t *device = nullptr;
    esp_err_t status = reader_device_open(&r->board, &device);
    if (status != ESP_OK) {
        ESP_LOGE(TAG, "Shared bus initialization failed: %s", esp_err_to_name(status));
        vTaskDelete(nullptr);
        return;
    }
    while (reader_device_mount(device) != ESP_OK) {
        ESP_LOGW(TAG,
                 "Insert FAT32 SD; button action retries. Last panel image remains untouched.");
        reader_event_t event;
        while (xQueueReceive(r->events, &event, pdMS_TO_TICKS(100)) != pdTRUE &&
               xQueueReceive(r->power, &event, 0) != pdTRUE) {
        }
    }
    status = reader_device_start_display(device);
    if (status != ESP_OK) {
        ESP_LOGE(TAG, "Display service failed: %s", esp_err_to_name(status));
        vTaskDelete(nullptr);
        return;
    }
    auto *frame = (uint8_t *)heap_caps_malloc(READER_FRAMEBUFFER_BYTES,
                                              MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!frame) {
        ESP_LOGE(TAG, "No framebuffer memory");
        vTaskDelete(nullptr);
        return;
    }
    reader::yield_hook = yield_reader;
    reader::Application *app = nullptr;
    xQueueReset(r->events);
    xQueueReset(r->power);
    bool needed = true, busy = false;
    uint32_t cookie = 0;
    for (;;) {
        try {
            if (!app) {
                app = new reader::Application("/sdcard");
                app->set_storage_retry(retry_storage, device);
            }
            reader_display_completion_t done;
            if (xQueueReceive(reader_device_completions(device), &done, 0) == pdTRUE) {
                if (!busy || done.cookie != cookie) {
                    ESP_LOGE(TAG, "Unexpected framebuffer completion; rendering held off");
                    continue;
                }
                busy = false;
                needed = app->displayed(done.result == READER_EPD_OK) || needed;
                ESP_LOGI(
                    TAG, "Heap free %u, minimum %u, largest %u; reader stack free %u; font peak %u",
                    (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                    (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL |
                                                              MALLOC_CAP_8BIT),
                    (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL |
                                                               MALLOC_CAP_8BIT),
                    (unsigned)uxTaskGetStackHighWaterMark(nullptr), (unsigned)app->font_peak());
            }
            reader_event_t event;
            if (xQueueReceive(r->power, &event, 0) == pdTRUE) {
                xQueueReset(r->events); // Don't replay pre-sleep taps after a wake.
                needed = app->event(event) || needed;
            }
            while (xQueueReceive(r->events, &event, 0) == pdTRUE)
                needed = app->event(event) || needed;
            if (needed && !busy && !app->sleeping()) {
                if (app->render(frame)) {
                    reader_display_request_t request{frame, ++cookie};
                    if (xQueueSend(reader_device_requests(device), &request, pdMS_TO_TICKS(100)) ==
                        pdTRUE)
                        busy = true;
                    else {
                        app->displayed(false);
                        ESP_LOGE(TAG, "Display request queue full");
                    }
                }
                needed = false;
            }
        } catch (const std::bad_alloc &) {
            ESP_LOGE(TAG, "Reader allocation limit; releasing book state; button retries");
            if (busy) {
                reader_display_completion_t release;
                xQueueReceive(reader_device_completions(device), &release, portMAX_DELAY);
                busy = false;
            }
            delete app;
            app = nullptr;
            needed = true;
            try {
                reader::Font fallback("/missing");
                reader_framebuffer_clear(frame, false);
                fallback.text(frame, 24, 150, "Memory limit reached", 26);
                fallback.text(frame, 24, 210, "Press a button to retry", 20);
                reader_display_request_t request{frame, ++cookie};
                if (xQueueSend(reader_device_requests(device), &request, pdMS_TO_TICKS(100)) ==
                    pdTRUE) {
                    reader_display_completion_t release;
                    xQueueReceive(reader_device_completions(device), &release, portMAX_DELAY);
                }
            } catch (const std::bad_alloc &) { /* Serial diagnostics remain available. */
            }
            reader_event_t retry;
            while (xQueueReceive(r->events, &retry, pdMS_TO_TICKS(100)) != pdTRUE &&
                   xQueueReceive(r->power, &retry, 0) != pdTRUE) {
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10) ? pdMS_TO_TICKS(10) : 1);
    }
}
extern "C" esp_err_t reader_runtime_start(const reader_board_config_t *board) {
    if (reader_board_validate(board, nullptr) != READER_BOARD_OK)
        return ESP_ERR_INVALID_ARG;
    auto *r = new (std::nothrow) Runtime{};
    if (!r)
        return ESP_ERR_NO_MEM;
    r->board = *board;
    r->events = xQueueCreate(32, sizeof(reader_event_t));
    r->power = xQueueCreate(1, sizeof(reader_event_t));
    if (!r->events || !r->power) {
        if (r->events)
            vQueueDelete(r->events);
        if (r->power)
            vQueueDelete(r->power);
        delete r;
        return ESP_ERR_NO_MEM;
    }
    esp_err_t status = reader_input_start(board, r->events, r->power);
    if (status != ESP_OK) {
        vQueueDelete(r->events);
        vQueueDelete(r->power);
        delete r;
        return status;
    }
    // Input must keep its queues/context alive even if later task allocation fails.
    if (xTaskCreate(reader_task, "reader", 16384, r, 2, nullptr) != pdPASS)
        return ESP_ERR_NO_MEM;
    return ESP_OK;
}
