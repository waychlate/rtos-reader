#include "reader_board.h"

#include <stddef.h>

_Static_assert(READER_PORTRAIT_WIDTH *READER_PORTRAIT_HEIGHT / 8u == READER_FRAMEBUFFER_BYTES,
               "Incorrect framebuffer size");

static int xiao_gpio_available(int gpio) {
    // D0..D10: 2,3,4,5,6,7,21,20,8,9,10.
    return (gpio >= 2 && gpio <= 10) || gpio == 20 || gpio == 21;
}

reader_board_status_t reader_board_validate(const reader_board_config_t *board,
                                            reader_board_issue_t *issue) {
    if (issue != NULL) {
        *issue = (reader_board_issue_t){READER_PIN_COUNT, READER_PIN_COUNT, -1};
    }
    if (board == NULL) {
        return READER_BOARD_INVALID_ARGUMENT;
    }
    for (int i = 0; i < READER_PIN_COUNT; ++i) {
        int gpio = board->gpio[i];
        if (i == READER_PIN_DISPLAY_POWER && gpio == -1) {
            continue;
        }
        // Both buttons unset selects serial input; only one unset is still an error.
        if ((i == READER_PIN_BUTTON_LEFT || i == READER_PIN_BUTTON_RIGHT) &&
            board->gpio[READER_PIN_BUTTON_LEFT] == -1 &&
            board->gpio[READER_PIN_BUTTON_RIGHT] == -1) {
            continue;
        }
        reader_board_status_t status = READER_BOARD_OK;
        int conflict = READER_PIN_COUNT;
        if (gpio == -1) {
            status = READER_BOARD_UNASSIGNED_PIN;
        } else if (gpio == 18 || gpio == 19) {
            status = READER_BOARD_USB_PIN;
        } else if (!xiao_gpio_available(gpio)) {
            status = READER_BOARD_UNAVAILABLE_PIN;
        } else {
            for (int j = 0; j < i; ++j) {
                if (board->gpio[j] == gpio) {
                    status = READER_BOARD_DUPLICATE_PIN;
                    conflict = j;
                    break;
                }
            }
        }
        if (status != READER_BOARD_OK) {
            if (issue != NULL) {
                *issue = (reader_board_issue_t){(reader_board_pin_t)i, (reader_board_pin_t)conflict,
                                                gpio};
            }
            return status;
        }
    }
    return READER_BOARD_OK;
}

const char *reader_board_pin_name(reader_board_pin_t pin) {
    static const char *const names[READER_PIN_COUNT] = {
        "SPI clock",    "SPI MOSI", "SPI MISO",    "display CS",   "display DC",   "display reset",
        "display BUSY", "SD CS",    "left button", "right button", "display power"};
    return pin >= 0 && pin < READER_PIN_COUNT ? names[pin] : "unknown pin";
}

const char *reader_board_status_name(reader_board_status_t status) {
    switch (status) {
    case READER_BOARD_OK:
        return "valid";
    case READER_BOARD_INVALID_ARGUMENT:
        return "missing configuration";
    case READER_BOARD_UNASSIGNED_PIN:
        return "pin not assigned";
    case READER_BOARD_USB_PIN:
        return "GPIO18/19 reserved for USB";
    case READER_BOARD_UNAVAILABLE_PIN:
        return "pin not exposed on XIAO ESP32-C3";
    case READER_BOARD_DUPLICATE_PIN:
        return "pin assigned to multiple signals";
    default:
        return "unknown configuration error";
    }
}
