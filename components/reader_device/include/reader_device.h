#pragma once
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "reader_epd.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct reader_device reader_device_t;
typedef struct {
    uint8_t *frame;
    uint32_t cookie;
} reader_display_request_t;
typedef struct {
    reader_epd_result_t result;
    uint32_t cookie;
    uint32_t elapsed_ms;
} reader_display_completion_t;
// Firmware-lifetime service. SD must initialize successfully before the panel runs.
esp_err_t reader_device_open(const reader_board_config_t *board, reader_device_t **out);
esp_err_t reader_device_mount(reader_device_t *device);
// Reader closes files and waits for display acknowledgement before calling.
esp_err_t reader_device_remount(reader_device_t *device);
esp_err_t reader_device_start_display(reader_device_t *device);
QueueHandle_t reader_device_requests(reader_device_t *device);
QueueHandle_t reader_device_completions(reader_device_t *device);
#ifdef __cplusplus
}
#endif
