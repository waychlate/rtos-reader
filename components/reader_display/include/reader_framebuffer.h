#pragma once

#include "reader_board.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define READER_PANEL_WIDTH 960u
#define READER_PANEL_HEIGHT 552u
#define READER_PANEL_ROW_BYTES (READER_PANEL_WIDTH / 8u)

// Native row-major, MSB-first, white=1. Logical drawing coordinates are portrait.
void reader_framebuffer_clear(uint8_t *buffer, bool black);
void reader_framebuffer_pixel(uint8_t *buffer, int x, int y, bool black);
void reader_framebuffer_test_pattern(uint8_t *buffer);

#ifdef __cplusplus
}
#endif
