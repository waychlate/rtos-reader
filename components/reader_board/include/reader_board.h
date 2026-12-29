#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define READER_PORTRAIT_WIDTH 552u
#define READER_PORTRAIT_HEIGHT 960u
#define READER_FRAMEBUFFER_BYTES 66240u

typedef enum {
    READER_PIN_SPI_SCLK,
    READER_PIN_SPI_MOSI,
    READER_PIN_SPI_MISO,
    READER_PIN_DISPLAY_CS,
    READER_PIN_DISPLAY_DC,
    READER_PIN_DISPLAY_RESET,
    READER_PIN_DISPLAY_BUSY,
    READER_PIN_SD_CS,
    READER_PIN_BUTTON_LEFT, // Both buttons -1: input comes from the serial console.
    READER_PIN_BUTTON_RIGHT,
    READER_PIN_DISPLAY_POWER, // Optional: -1 when HAT PWR is held high externally.
    READER_PIN_COUNT
} reader_board_pin_t;

typedef struct {
    // ESP32 GPIO numbers, not XIAO D-labels. -1 means not assigned.
    int gpio[READER_PIN_COUNT];
} reader_board_config_t;

typedef enum {
    READER_BOARD_OK,
    READER_BOARD_INVALID_ARGUMENT,
    READER_BOARD_UNASSIGNED_PIN,
    READER_BOARD_USB_PIN,
    READER_BOARD_UNAVAILABLE_PIN,
    READER_BOARD_DUPLICATE_PIN
} reader_board_status_t;

typedef struct {
    reader_board_pin_t pin;
    reader_board_pin_t conflicting_pin;
    int gpio;
} reader_board_issue_t;

const reader_board_config_t *reader_board_config(void);
// Pure validation: no GPIO configuration or hardware allocations.
reader_board_status_t reader_board_validate(const reader_board_config_t *board,
                                            reader_board_issue_t *issue);
const char *reader_board_pin_name(reader_board_pin_t pin);
const char *reader_board_status_name(reader_board_status_t status);

#ifdef __cplusplus
}
#endif
