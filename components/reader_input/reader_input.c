#include "reader_input.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/task.h"
#include <stdlib.h>
#include <unistd.h>
static const char *TAG = "input";
typedef struct {
    int left, right;
    QueueHandle_t edges, events, power;
} input_t;
static input_t *running;
static portMUX_TYPE overflow_lock = portMUX_INITIALIZER_UNLOCKED;
static unsigned edge_drops;
static void edge_isr(void *arg) {
    input_t *s = arg;
    uint8_t edge = 1;
    BaseType_t wake = pdFALSE;
    if (xQueueSendFromISR(s->edges, &edge, &wake) != pdTRUE) {
        portENTER_CRITICAL_ISR(&overflow_lock);
        edge_drops++;
        portEXIT_CRITICAL_ISR(&overflow_lock);
    }
    if (wake)
        portYIELD_FROM_ISR();
}
static void post_event(input_t *s, reader_event_t event) {
    if (event == READER_EVENT_SLEEP || event == READER_EVENT_WAKE) {
        // A one-slot state mailbox cannot lose wake behind a full tap queue.
        xQueueOverwrite(s->power, &event);
    } else if (event != READER_EVENT_NONE && xQueueSend(s->events, &event, 0) != pdTRUE)
        ESP_LOGW(TAG, "Semantic input queue full; event dropped");
}
static reader_event_t key_event(char key) {
    switch (key) {
    case 'a':
        return READER_EVENT_LEFT;
    case 'd':
        return READER_EVENT_RIGHT;
    case 'A':
        return READER_EVENT_HOLD_LEFT;
    case 'D':
        return READER_EVENT_HOLD_RIGHT;
    case 's':
        return READER_EVENT_SLEEP;
    case 'w':
        return READER_EVENT_WAKE;
    default:
        return READER_EVENT_NONE;
    }
}
static void serial_task(void *arg) {
    input_t *s = arg;
    ESP_LOGI(TAG, "Serial input: a/d tap left/right, A/D hold left/right, s sleep, w wake");
    for (;;) {
        // The console has no driver installed, so read() returns at once when idle.
        // ponytail: polls at 20 ms; install the USB driver and block if idle wakeups matter.
        char key;
        while (read(STDIN_FILENO, &key, 1) == 1)
            post_event(s, key_event(key));
        vTaskDelay(pdMS_TO_TICKS(20) ? pdMS_TO_TICKS(20) : 1);
    }
}
static void input_task(void *arg) {
    input_t *s = arg;
    reader_gesture_t gesture = {0};
    for (;;) {
        uint8_t edge;
        xQueueReceive(s->edges, &edge, pdMS_TO_TICKS(10) ? pdMS_TO_TICKS(10) : 1);
        // Sampling current levels also recovers dropped/bouncing edge notifications.
        uint8_t mask = (!gpio_get_level(s->left)) | ((!gpio_get_level(s->right)) << 1);
        reader_event_t event =
            reader_gesture_update(&gesture, mask, (uint64_t)esp_timer_get_time() / 1000);
        post_event(s, event);
        portENTER_CRITICAL(&overflow_lock);
        unsigned drops = edge_drops;
        edge_drops = 0;
        portEXIT_CRITICAL(&overflow_lock);
        if (drops)
            ESP_LOGW(TAG, "%u raw edge notifications dropped; GPIO state resampled", drops);
    }
}
esp_err_t reader_input_start(const reader_board_config_t *board, QueueHandle_t events,
                             QueueHandle_t power_events) {
    if (!events || !power_events || reader_board_validate(board, NULL) != READER_BOARD_OK)
        return ESP_ERR_INVALID_ARG;
    if (running)
        return ESP_ERR_INVALID_STATE;
    input_t *s = calloc(1, sizeof *s);
    if (!s)
        return ESP_ERR_NO_MEM;
    s->left = board->gpio[READER_PIN_BUTTON_LEFT];
    s->right = board->gpio[READER_PIN_BUTTON_RIGHT];
    s->events = events;
    s->power = power_events;
    if (s->left == -1) { // Validation guarantees both buttons are unset together.
        if (xTaskCreate(serial_task, "input", 3072, s, 5, NULL) != pdPASS) {
            free(s);
            return ESP_ERR_NO_MEM;
        }
        running = s;
        return ESP_OK;
    }
    s->edges = xQueueCreate(16, sizeof(uint8_t));
    if (!s->edges) {
        free(s);
        return ESP_ERR_NO_MEM;
    }
    gpio_config_t c = {.pin_bit_mask = (1ULL << s->left) | (1ULL << s->right),
                       .mode = GPIO_MODE_INPUT,
                       .pull_up_en = GPIO_PULLUP_ENABLE,
                       .intr_type = GPIO_INTR_ANYEDGE};
    esp_err_t r = gpio_config(&c);
    bool own_isr = false;
    if (r == ESP_OK) {
        r = gpio_install_isr_service(0);
        own_isr = (r == ESP_OK);
        if (r == ESP_ERR_INVALID_STATE)
            r = ESP_OK;
    }
    bool left_added = false, right_added = false;
    if (r == ESP_OK) {
        r = gpio_isr_handler_add(s->left, edge_isr, s);
        left_added = r == ESP_OK;
    }
    if (r == ESP_OK) {
        r = gpio_isr_handler_add(s->right, edge_isr, s);
        right_added = r == ESP_OK;
    }
    if (r == ESP_OK && xTaskCreate(input_task, "input", 3072, s, 5, NULL) != pdPASS)
        r = ESP_ERR_NO_MEM;
    if (r != ESP_OK) {
        if (left_added)
            gpio_isr_handler_remove(s->left);
        if (right_added)
            gpio_isr_handler_remove(s->right);
        if (own_isr)
            gpio_uninstall_isr_service();
        gpio_reset_pin(s->left);
        gpio_reset_pin(s->right);
        vQueueDelete(s->edges);
        free(s);
        return r;
    }
    running = s;
    return ESP_OK;
}
