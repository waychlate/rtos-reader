#pragma once
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "reader_board.h"
#include "reader_gesture.h"
#ifdef __cplusplus
extern "C" {
#endif
// Queue items are reader_event_t. Active-low buttons use internal pull-ups.
// With both button pins at -1, keys typed in the serial monitor post the events instead.
esp_err_t reader_input_start(const reader_board_config_t *board, QueueHandle_t events,
                             QueueHandle_t power_events);

#ifdef __cplusplus
}
#endif
