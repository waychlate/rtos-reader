#pragma once

#include "esp_err.h"
#include "reader_board.h"

#ifdef __cplusplus
extern "C" {
#endif

// Starts exactly one task. Caller removes SD first and supplies a valid board.
// This bring-up transport owns SPI2; replace with the shared-bus owner in T04.
esp_err_t reader_display_bringup_start(const reader_board_config_t *board);

#ifdef __cplusplus
}
#endif
