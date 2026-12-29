#include "esp_heap_caps.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "reader_board.h"
#include "reader_display_bringup.h"
#include "reader_runtime.h"
#include "sdkconfig.h"

#if !CONFIG_IDF_TARGET_ESP32C3
#error "rtos-reader supports the XIAO ESP32-C3 only"
#endif

static const char *TAG = "reader";

void app_main(void) {
    ESP_LOGI(TAG, "rtos-reader starting on %s; ESP-IDF %s", CONFIG_IDF_TARGET,
             esp_get_idf_version());
    ESP_LOGI(TAG, "Portrait %u x %u; framebuffer %u bytes; free internal heap %u bytes",
             READER_PORTRAIT_WIDTH, READER_PORTRAIT_HEIGHT, READER_FRAMEBUFFER_BYTES,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));

    const reader_board_config_t *board = reader_board_config();
    reader_board_issue_t issue;
    reader_board_status_t status = reader_board_validate(board, &issue);
    if (status != READER_BOARD_OK) {
        ESP_LOGE(TAG, "Board configuration: %s (%s, GPIO %d)", reader_board_status_name(status),
                 reader_board_pin_name(issue.pin), issue.gpio);
        if (status == READER_BOARD_DUPLICATE_PIN) {
            ESP_LOGE(TAG, "Conflicts with %s", reader_board_pin_name(issue.conflicting_pin));
        }
        ESP_LOGW(TAG, "Hardware startup stopped. Set pins in idf.py menuconfig -> Reader board.");
        // Returning deletes the ESP-IDF main task. The scheduler and USB remain active.
        return;
    }

#if CONFIG_READER_DISPLAY_BRINGUP
    ESP_LOGW(TAG, "Display-only bring-up enabled: SD card must be removed until T04.");
    esp_err_t result = reader_display_bringup_start(board);
    if (result != ESP_OK) {
        ESP_LOGE(TAG, "Could not start display task: %s", esp_err_to_name(result));
    }
#else
    esp_err_t result = reader_runtime_start(board);
    if (result != ESP_OK)
        ESP_LOGE(TAG, "Reader startup failed: %s", esp_err_to_name(result));
#endif
}
