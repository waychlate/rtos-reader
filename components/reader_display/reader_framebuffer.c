#include "reader_framebuffer.h"

#include <stddef.h>
#include <string.h>

_Static_assert(READER_PANEL_ROW_BYTES *READER_PANEL_HEIGHT == READER_FRAMEBUFFER_BYTES,
               "Panel geometry must match the single framebuffer");

void reader_framebuffer_clear(uint8_t *buffer, bool black) {
    if (buffer != NULL) {
        memset(buffer, black ? 0x00 : 0xff, READER_FRAMEBUFFER_BYTES);
    }
}

void reader_framebuffer_pixel(uint8_t *buffer, int x, int y, bool black) {
    if (buffer == NULL || x < 0 || y < 0 || x >= (int)READER_PORTRAIT_WIDTH ||
        y >= (int)READER_PORTRAIT_HEIGHT) {
        return;
    }
    // Rotate portrait into native scan rows. Physical orientation needs panel QA.
    unsigned native_x = (unsigned)y;
    unsigned native_y = READER_PANEL_HEIGHT - 1u - (unsigned)x;
    unsigned offset = native_y * READER_PANEL_ROW_BYTES + native_x / 8u;
    uint8_t mask = (uint8_t)(0x80u >> (native_x % 8u));
    if (black) {
        buffer[offset] &= (uint8_t)~mask;
    } else {
        buffer[offset] |= mask;
    }
}

static void rect(uint8_t *buffer, int x, int y, int w, int h) {
    for (int j = 0; j < h; ++j) {
        for (int i = 0; i < w; ++i) {
            reader_framebuffer_pixel(buffer, x + i, y + j, true);
        }
    }
}

static void digit(uint8_t *buffer, int x, int y, unsigned value) {
    static const uint8_t rows[4][7] = {{0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e},
                                       {0x0e, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1f},
                                       {0x1e, 0x01, 0x01, 0x0e, 0x01, 0x01, 0x1e},
                                       {0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02}};
    for (int j = 0; j < 7; ++j) {
        for (int i = 0; i < 5; ++i) {
            if (rows[value - 1][j] & (0x10u >> i)) {
                rect(buffer, x + i * 6, y + j * 6, 6, 6);
            }
        }
    }
}

void reader_framebuffer_test_pattern(uint8_t *buffer) {
    reader_framebuffer_clear(buffer, false);
    rect(buffer, 0, 0, 552, 3);
    rect(buffer, 0, 957, 552, 3);
    rect(buffer, 0, 0, 3, 960);
    rect(buffer, 549, 0, 3, 960);
    digit(buffer, 20, 20, 1);
    digit(buffer, 502, 20, 2);
    digit(buffer, 20, 898, 3);
    digit(buffer, 502, 898, 4);
    // Asymmetric UP label and arrow make rotation/mirroring errors obvious.
    static const uint8_t up[2][7] = {{0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e},
                                     {0x1e, 0x11, 0x11, 0x1e, 0x10, 0x10, 0x10}};
    for (int c = 0; c < 2; ++c) {
        for (int j = 0; j < 7; ++j) {
            for (int i = 0; i < 5; ++i) {
                if (up[c][j] & (0x10u >> i)) {
                    rect(buffer, 242 + c * 36 + i * 6, 100 + j * 6, 6, 6);
                }
            }
        }
    }
    rect(buffer, 272, 210, 8, 300);
    for (int i = 0; i < 70; ++i) {
        rect(buffer, 276 - i, 180 + i, 2 * i + 1, 2);
    }
    // Different left/right band spacing and a black square test address/polarity.
    for (int i = 0; i < 8; ++i) {
        rect(buffer, 40, 600 + i * 12, 160, 4);
        rect(buffer, 350 + i * 12, 600, 4, 160);
    }
    rect(buffer, 40, 770, 80, 80);
}
