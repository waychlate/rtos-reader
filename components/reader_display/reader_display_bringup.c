#include "reader_display_bringup.h"
#include "reader_epd.h"

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include <stdlib.h>
#include <string.h>

#define TRANSFER_BYTES 1024u
#define DISPLAY_STACK_BYTES 4096u
#define DISPLAY_PRIORITY 3u

static const char *TAG = "display";
static bool started;

typedef struct {
    reader_board_config_t board;
    spi_device_handle_t device;
    uint8_t *transfer;
    uint64_t configured_pins;
    bool bus_initialized;
} bringup_t;

static esp_err_t output(bringup_t *ctx, reader_board_pin_t signal, int level) {
    int pin = ctx->board.gpio[signal];
    if (pin == -1) {
        return ESP_OK; // Optional external PWR control only.
    }
    // Set the output latch before enabling the pin to avoid low CS glitches.
    esp_err_t result = gpio_set_level(pin, level);
    if (result != ESP_OK) {
        return result;
    }
    gpio_config_t config = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_OUTPUT,
    };
    result = gpio_config(&config);
    if (result == ESP_OK) {
        ctx->configured_pins |= 1ULL << pin;
    }
    return result;
}

static void delay_ms(void *context, uint32_t ms) {
    (void)context;
    // pdMS_TO_TICKS(1) may be zero at a 100 Hz tick rate; always block at least once.
    if (ms == 2) {
        // Preserve the vendor reset pulse instead of rounding 2 ms to a 10 ms tick.
        esp_rom_delay_us(2000);
    } else {
        vTaskDelay((ms + portTICK_PERIOD_MS - 1u) / portTICK_PERIOD_MS);
    }
}

static uint64_t now_ms(void *context) {
    (void)context;
    return (uint64_t)esp_timer_get_time() / 1000u;
}

static reader_epd_result_t write_bytes(void *context, bool data, const uint8_t *bytes,
                                       size_t size) {
    bringup_t *ctx = context;
    esp_err_t result = gpio_set_level(ctx->board.gpio[READER_PIN_DISPLAY_DC], data);
    if (result != ESP_OK) {
        return READER_EPD_IO_ERROR;
    }
    while (size != 0) {
        size_t chunk = size > TRANSFER_BYTES ? TRANSFER_BYTES : size;
        memcpy(ctx->transfer, bytes, chunk);
        spi_transaction_t tx = {.length = chunk * 8u, .tx_buffer = ctx->transfer};
        // Synchronous completion keeps scratch bytes valid through the DMA transfer.
        result = spi_device_transmit(ctx->device, &tx);
        if (result != ESP_OK) {
            ESP_LOGE(TAG, "SPI transfer: %s", esp_err_to_name(result));
            return READER_EPD_IO_ERROR;
        }
        bytes += chunk;
        size -= chunk;
    }
    return READER_EPD_OK;
}

static reader_epd_result_t reset_pin(void *context, bool high) {
    bringup_t *ctx = context;
    return gpio_set_level(ctx->board.gpio[READER_PIN_DISPLAY_RESET], high) == ESP_OK
               ? READER_EPD_OK
               : READER_EPD_IO_ERROR;
}

static reader_epd_result_t busy_pin(void *context, bool *high) {
    bringup_t *ctx = context;
    *high = gpio_get_level(ctx->board.gpio[READER_PIN_DISPLAY_BUSY]) != 0;
    return READER_EPD_OK;
}

static esp_err_t transport_init(bringup_t *ctx) {
    esp_err_t result;
#define SET_OUTPUT(signal, level)                                                                  \
    do {                                                                                           \
        result = output(ctx, signal, level);                                                       \
        if (result != ESP_OK) {                                                                    \
            return result;                                                                         \
        }                                                                                          \
    } while (0)
    SET_OUTPUT(READER_PIN_SD_CS, 1);
    SET_OUTPUT(READER_PIN_DISPLAY_CS, 1);
    SET_OUTPUT(READER_PIN_DISPLAY_RESET, 1);
    SET_OUTPUT(READER_PIN_DISPLAY_DC, 0);
    SET_OUTPUT(READER_PIN_DISPLAY_POWER, 0);
#undef SET_OUTPUT
    int busy = ctx->board.gpio[READER_PIN_DISPLAY_BUSY];
    gpio_config_t config = {
        .pin_bit_mask = 1ULL << busy,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE, // Disconnected BUSY fails as stuck high.
    };
    result = gpio_config(&config);
    if (result != ESP_OK) {
        return result;
    }
    ctx->configured_pins |= 1ULL << busy;
    spi_bus_config_t bus = {
        .mosi_io_num = ctx->board.gpio[READER_PIN_SPI_MOSI],
        .miso_io_num = ctx->board.gpio[READER_PIN_SPI_MISO],
        .sclk_io_num = ctx->board.gpio[READER_PIN_SPI_SCLK],
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = TRANSFER_BYTES,
    };
    result = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
    if (result != ESP_OK) {
        return result;
    }
    ctx->bus_initialized = true;
    spi_device_interface_config_t device = {
        .clock_speed_hz = CONFIG_READER_DISPLAY_SPI_HZ,
        .mode = 0,
        .spics_io_num = ctx->board.gpio[READER_PIN_DISPLAY_CS],
        .queue_size = 1,
    };
    result = spi_bus_add_device(SPI2_HOST, &device, &ctx->device);
    if (result != ESP_OK) {
        return result;
    }
    ctx->transfer = heap_caps_malloc(TRANSFER_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (ctx->transfer == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (ctx->board.gpio[READER_PIN_DISPLAY_POWER] != -1) {
        result = gpio_set_level(ctx->board.gpio[READER_PIN_DISPLAY_POWER], 1);
        if (result != ESP_OK) {
            return result;
        }
    }
    delay_ms(ctx, 20);
    return ESP_OK;
}

static void transport_destroy(bringup_t *ctx) {
    int power = ctx->board.gpio[READER_PIN_DISPLAY_POWER];
    if (power != -1 && (ctx->configured_pins & (1ULL << power))) {
        gpio_set_level(power, 0);
    }
    if (ctx->device != NULL) {
        spi_bus_remove_device(ctx->device);
    }
    if (ctx->bus_initialized) {
        spi_bus_free(SPI2_HOST);
    }
    heap_caps_free(ctx->transfer);
    for (int pin = 0; pin <= 21; ++pin) {
        if (ctx->configured_pins & (1ULL << pin)) {
            // Keep optional PWR actively low; a floating PWR is not a safe shutdown.
            if (pin != power) {
                gpio_reset_pin(pin);
            }
        }
    }
}

static void display_task(void *argument) {
    bringup_t *ctx = argument;
    uint8_t *frame =
        heap_caps_malloc(READER_FRAMEBUFFER_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    reader_epd_t panel = {0};
    reader_epd_result_t result = READER_EPD_INVALID_STATE;
    if (frame == NULL) {
        ESP_LOGE(TAG, "Could not allocate %u-byte framebuffer", READER_FRAMEBUFFER_BYTES);
        goto done;
    }
    reader_framebuffer_test_pattern(frame);
    esp_err_t transport_result = transport_init(ctx);
    if (transport_result != ESP_OK) {
        ESP_LOGE(TAG, "Transport setup: %s", esp_err_to_name(transport_result));
        goto done;
    }
    reader_epd_io_t io = {
        .context = ctx,
        .write = write_bytes,
        .reset = reset_pin,
        .busy = busy_pin,
        .now_ms = now_ms,
        .delay_ms = delay_ms,
    };
    result = reader_epd_init(&panel, &io, CONFIG_READER_DISPLAY_BUSY_TIMEOUT_MS);
    if (result == READER_EPD_OK) {
        int64_t start = esp_timer_get_time();
        result = reader_epd_display_full(&panel, frame, READER_FRAMEBUFFER_BYTES);
        ESP_LOGI(TAG, "Transfer + refresh: %lld ms",
                 (long long)((esp_timer_get_time() - start) / 1000));
    }
    if (result == READER_EPD_OK) {
        result = reader_epd_sleep(&panel);
    }
    if (result == READER_EPD_OK) {
        ESP_LOGI(TAG, "Pattern displayed and panel slept. Verify UP and corners 1/2/3/4.");
    } else {
        ESP_LOGE(TAG, "Bring-up failed: %s; reset/init is required before retry",
                 reader_epd_result_name(result));
        if (ctx->board.gpio[READER_PIN_DISPLAY_POWER] == -1) {
            ESP_LOGW(TAG, "No PWR control: disconnect panel power if shutdown failed.");
        }
    }

done:
    transport_destroy(ctx);
    heap_caps_free(frame);
    free(ctx);
    ESP_LOGI(TAG, "Task stack minimum free %u bytes; internal heap minimum %u bytes",
             (unsigned)uxTaskGetStackHighWaterMark(NULL),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    // A task function must delete itself instead of returning into FreeRTOS.
    vTaskDelete(NULL);
}

esp_err_t reader_display_bringup_start(const reader_board_config_t *board) {
    if (reader_board_validate(board, NULL) != READER_BOARD_OK) {
        return ESP_ERR_INVALID_ARG;
    }
    if (started) {
        return ESP_ERR_INVALID_STATE;
    }
    bringup_t *ctx = calloc(1, sizeof *ctx);
    if (ctx == NULL) {
        return ESP_ERR_NO_MEM;
    }
    ctx->board = *board;
    started = true;
    if (xTaskCreate(display_task, "display", DISPLAY_STACK_BYTES, ctx, DISPLAY_PRIORITY, NULL) !=
        pdPASS) {
        started = false;
        free(ctx);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
