#include "reader_device.h"
#include "driver/gpio.h"
#include "driver/sdspi_host.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "sdmmc_cmd.h"
#include <stdlib.h>
#include <string.h>
static const char *TAG = "device";
struct reader_device {
    reader_board_config_t board;
    SemaphoreHandle_t bus_lock;
    spi_device_handle_t display;
    sdmmc_card_t *card;
    uint8_t *scratch;
    QueueHandle_t requests, completions;
    bool display_started;
};
static esp_err_t output(reader_device_t *d, reader_board_pin_t signal, int value) {
    int pin = d->board.gpio[signal];
    if (pin < 0)
        return ESP_OK;
    esp_err_t r = gpio_set_level(pin, value);
    if (r != ESP_OK)
        return r;
    gpio_config_t c = {.pin_bit_mask = 1ULL << pin, .mode = GPIO_MODE_OUTPUT};
    return gpio_config(&c);
}
static void pause_ms(void *context, uint32_t ms) {
    (void)context;
    if (ms == 2) {
        // Preserve the vendor reset pulse instead of rounding 2 ms to a 10 ms tick.
        esp_rom_delay_us(2000);
    } else {
        vTaskDelay((ms + portTICK_PERIOD_MS - 1u) / portTICK_PERIOD_MS);
    }
}
static uint64_t clock_ms(void *context) {
    (void)context;
    return (uint64_t)esp_timer_get_time() / 1000;
}
static reader_epd_result_t reset(void *context, bool high) {
    reader_device_t *d = context;
    return gpio_set_level(d->board.gpio[READER_PIN_DISPLAY_RESET], high) == ESP_OK
               ? READER_EPD_OK
               : READER_EPD_IO_ERROR;
}
static reader_epd_result_t busy(void *context, bool *high) {
    reader_device_t *d = context;
    *high = gpio_get_level(d->board.gpio[READER_PIN_DISPLAY_BUSY]) != 0;
    return READER_EPD_OK;
}
static reader_epd_result_t write_bytes(void *context, bool data, const uint8_t *bytes,
                                       size_t size) {
    reader_device_t *d = context;
    if (xSemaphoreTake(d->bus_lock, pdMS_TO_TICKS(1000)) != pdTRUE)
        return READER_EPD_TIMEOUT;
    esp_err_t r = gpio_set_level(d->board.gpio[READER_PIN_DISPLAY_DC], data);
    while (r == ESP_OK && size) {
        size_t n = size > 1024 ? 1024 : size;
        memcpy(d->scratch, bytes, n);
        spi_transaction_t tx = {.length = n * 8, .tx_buffer = d->scratch};
        r = spi_device_transmit(d->display, &tx);
        bytes += n;
        size -= n;
    }
    xSemaphoreGive(d->bus_lock);
    return r == ESP_OK ? READER_EPD_OK : READER_EPD_IO_ERROR;
}
esp_err_t reader_device_open(const reader_board_config_t *board, reader_device_t **out) {
    if (!out || reader_board_validate(board, NULL) != READER_BOARD_OK)
        return ESP_ERR_INVALID_ARG;
    *out = NULL;
    reader_device_t *d = calloc(1, sizeof *d);
    if (!d)
        return ESP_ERR_NO_MEM;
    d->board = *board;
    d->bus_lock = xSemaphoreCreateMutex();
    d->requests = xQueueCreate(1, sizeof(reader_display_request_t));
    d->completions = xQueueCreate(1, sizeof(reader_display_completion_t));
    esp_err_t r = ESP_OK;
    if (!d->bus_lock || !d->requests || !d->completions) {
        r = ESP_ERR_NO_MEM;
        goto fail;
    }
    const reader_board_pin_t pins[] = {READER_PIN_DISPLAY_CS, READER_PIN_SD_CS,
                                       READER_PIN_DISPLAY_RESET, READER_PIN_DISPLAY_DC,
                                       READER_PIN_DISPLAY_POWER};
    for (unsigned i = 0; i < sizeof pins / sizeof pins[0]; i++) {
        r = output(d, pins[i],
                   pins[i] == READER_PIN_DISPLAY_CS || pins[i] == READER_PIN_SD_CS ||
                       pins[i] == READER_PIN_DISPLAY_RESET);
        if (r != ESP_OK)
            goto fail;
    }
    gpio_config_t c = {.pin_bit_mask = 1ULL << board->gpio[READER_PIN_DISPLAY_BUSY],
                       .mode = GPIO_MODE_INPUT,
                       .pull_up_en = GPIO_PULLUP_ENABLE};
    r = gpio_config(&c);
    if (r != ESP_OK)
        goto fail;
    spi_bus_config_t bus = {.mosi_io_num = board->gpio[READER_PIN_SPI_MOSI],
                            .miso_io_num = board->gpio[READER_PIN_SPI_MISO],
                            .sclk_io_num = board->gpio[READER_PIN_SPI_SCLK],
                            .quadwp_io_num = -1,
                            .quadhd_io_num = -1,
                            .max_transfer_sz = 4096};
    r = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
    if (r != ESP_OK)
        goto fail;
    *out = d;
    return ESP_OK;
fail:
    if (d->bus_lock)
        vSemaphoreDelete(d->bus_lock);
    if (d->requests)
        vQueueDelete(d->requests);
    if (d->completions)
        vQueueDelete(d->completions);
    free(d);
    return r;
}
esp_err_t reader_device_mount(reader_device_t *d) {
    if (!d)
        return ESP_ERR_INVALID_ARG;
    if (d->card)
        return ESP_OK;
    if (xSemaphoreTake(d->bus_lock, pdMS_TO_TICKS(1000)) != pdTRUE)
        return ESP_ERR_TIMEOUT;
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;
    host.max_freq_khz = 10000;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = SPI2_HOST;
    slot.gpio_cs = d->board.gpio[READER_PIN_SD_CS];
    esp_vfs_fat_sdmmc_mount_config_t config = {
        .format_if_mount_failed = false, .max_files = 8, .allocation_unit_size = 4096};
    esp_err_t r = esp_vfs_fat_sdspi_mount("/sdcard", &host, &slot, &config, &d->card);
    xSemaphoreGive(d->bus_lock);
    if (r != ESP_OK) {
        d->card = NULL;
        ESP_LOGE(TAG, "SD mount failed (%s); panel traffic held off; press a button to retry",
                 esp_err_to_name(r));
    }
    return r;
}
esp_err_t reader_device_remount(reader_device_t *d) {
    if (!d)
        return ESP_ERR_INVALID_ARG;
    if (xSemaphoreTake(d->bus_lock, pdMS_TO_TICKS(1000)) != pdTRUE)
        return ESP_ERR_TIMEOUT;
    esp_err_t result = ESP_OK;
    if (d->card)
        result = esp_vfs_fat_sdcard_unmount("/sdcard", d->card);
    d->card = NULL;
    xSemaphoreGive(d->bus_lock);
    if (result != ESP_OK)
        return result;
    return reader_device_mount(d);
}
static void display_task(void *arg) {
    reader_device_t *d = arg;
    reader_epd_io_t io = {.context = d,
                          .write = write_bytes,
                          .reset = reset,
                          .busy = busy,
                          .now_ms = clock_ms,
                          .delay_ms = pause_ms};
    for (;;) {
        reader_display_request_t request;
        xQueueReceive(d->requests, &request, portMAX_DELAY);
        int64_t start = esp_timer_get_time();
        reader_epd_t panel = {0};
        int power = d->board.gpio[READER_PIN_DISPLAY_POWER];
        reader_epd_result_t result = d->card ? READER_EPD_OK : READER_EPD_IO_ERROR;
        // A failed remount holds panel traffic off until SD is back in SPI mode.
        if (result == READER_EPD_OK && power >= 0 && gpio_set_level(power, 1) != ESP_OK)
            result = READER_EPD_IO_ERROR;
        if (result == READER_EPD_OK) {
            pause_ms(d, 20);
            result = reader_epd_init(&panel, &io, CONFIG_READER_DISPLAY_BUSY_TIMEOUT_MS);
        }
        if (result == READER_EPD_OK)
            result = reader_epd_display_full(&panel, request.frame, READER_FRAMEBUFFER_BYTES);
        if (result == READER_EPD_OK)
            result = reader_epd_sleep(&panel);
        if (power >= 0)
            gpio_set_level(power, 0);
        reader_display_completion_t done = {.result = result,
                                            .cookie = request.cookie,
                                            .elapsed_ms =
                                                (uint32_t)((esp_timer_get_time() - start) / 1000)};
        if (result != READER_EPD_OK)
            ESP_LOGE(TAG, "Frame %lu failed: %s", (unsigned long)request.cookie,
                     reader_epd_result_name(result));
        ESP_LOGI(TAG, "Frame %lu: %lu ms; display stack free %u bytes",
                 (unsigned long)request.cookie, (unsigned long)done.elapsed_ms,
                 (unsigned)uxTaskGetStackHighWaterMark(NULL));
        // Buffer is no longer accessed after this acknowledgement, even on error.
        xQueueSend(d->completions, &done, portMAX_DELAY);
    }
}
esp_err_t reader_device_start_display(reader_device_t *d) {
    if (!d || !d->card)
        return ESP_ERR_INVALID_STATE;
    if (d->display_started)
        return ESP_ERR_INVALID_STATE;
    d->scratch = heap_caps_malloc(1024, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    if (!d->scratch)
        return ESP_ERR_NO_MEM;
    spi_device_interface_config_t c = {.clock_speed_hz = CONFIG_READER_DISPLAY_SPI_HZ,
                                       .mode = 0,
                                       .spics_io_num = d->board.gpio[READER_PIN_DISPLAY_CS],
                                       .queue_size = 1};
    esp_err_t r = spi_bus_add_device(SPI2_HOST, &c, &d->display);
    if (r != ESP_OK) {
        heap_caps_free(d->scratch);
        d->scratch = NULL;
        return r;
    }
    if (xTaskCreate(display_task, "display", 4096, d, 3, NULL) != pdPASS) {
        spi_bus_remove_device(d->display);
        d->display = NULL;
        heap_caps_free(d->scratch);
        d->scratch = NULL;
        return ESP_ERR_NO_MEM;
    }
    d->display_started = true;
    return ESP_OK;
}
QueueHandle_t reader_device_requests(reader_device_t *d) {
    return d ? d->requests : NULL;
}
QueueHandle_t reader_device_completions(reader_device_t *d) {
    return d ? d->completions : NULL;
}
