#include "reader_board.h"
#include "sdkconfig.h"

const reader_board_config_t *reader_board_config(void) {
    static const reader_board_config_t board = {
        .gpio = {
            [READER_PIN_SPI_SCLK] = CONFIG_READER_PIN_SPI_SCLK,
            [READER_PIN_SPI_MOSI] = CONFIG_READER_PIN_SPI_MOSI,
            [READER_PIN_SPI_MISO] = CONFIG_READER_PIN_SPI_MISO,
            [READER_PIN_DISPLAY_CS] = CONFIG_READER_PIN_DISPLAY_CS,
            [READER_PIN_DISPLAY_DC] = CONFIG_READER_PIN_DISPLAY_DC,
            [READER_PIN_DISPLAY_RESET] = CONFIG_READER_PIN_DISPLAY_RESET,
            [READER_PIN_DISPLAY_BUSY] = CONFIG_READER_PIN_DISPLAY_BUSY,
            [READER_PIN_SD_CS] = CONFIG_READER_PIN_SD_CS,
            [READER_PIN_BUTTON_LEFT] = CONFIG_READER_PIN_BUTTON_LEFT,
            [READER_PIN_BUTTON_RIGHT] = CONFIG_READER_PIN_BUTTON_RIGHT,
            [READER_PIN_DISPLAY_POWER] = CONFIG_READER_PIN_DISPLAY_POWER,
        }};
    return &board;
}
