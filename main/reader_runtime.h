#pragma once
#include "esp_err.h"
#include "reader_board.h"
#ifdef __cplusplus
extern "C" {
#endif
esp_err_t reader_runtime_start(const reader_board_config_t *board);
#ifdef __cplusplus
}
#endif
