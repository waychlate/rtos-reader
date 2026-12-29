#include "reader_framebuffer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "Line %d: %s\n", __LINE__, #c);                                        \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

int main(int argc, char **argv) {
    static uint8_t guarded[READER_FRAMEBUFFER_BYTES + 2];
    guarded[0] = 0xa5;
    guarded[sizeof guarded - 1] = 0x5a;
    uint8_t *buffer = &guarded[1];
    reader_framebuffer_clear(buffer, false);
    reader_framebuffer_pixel(buffer, 0, 0, true);
    CHECK(buffer[551 * 120] == 0x7f);
    reader_framebuffer_pixel(buffer, 551, 0, true);
    CHECK(buffer[0] == 0x7f);
    reader_framebuffer_pixel(buffer, 0, 959, true);
    CHECK(buffer[66239] == 0xfe);
    reader_framebuffer_pixel(buffer, 551, 959, true);
    CHECK(buffer[119] == 0xfe);
    reader_framebuffer_pixel(buffer, 0, 0, false);
    CHECK(buffer[551 * 120] == 0xff);
    reader_framebuffer_clear(buffer, false);
    reader_framebuffer_pixel(buffer, -1, 0, true);
    reader_framebuffer_pixel(buffer, 0, -1, true);
    reader_framebuffer_pixel(buffer, 552, 0, true);
    reader_framebuffer_pixel(buffer, 0, 960, true);
    for (unsigned i = 0; i < READER_FRAMEBUFFER_BYTES; ++i) {
        CHECK(buffer[i] == 0xff);
    }
    for (int y = 0; y < 960; ++y) {
        for (int x = 0; x < 552; ++x) {
            reader_framebuffer_pixel(buffer, x, y, true);
        }
    }
    for (unsigned i = 0; i < READER_FRAMEBUFFER_BYTES; ++i) {
        CHECK(buffer[i] == 0x00);
    }
    reader_framebuffer_test_pattern(buffer);
    CHECK(guarded[0] == 0xa5 && guarded[sizeof guarded - 1] == 0x5a);
    reader_framebuffer_pixel(NULL, 0, 0, true);
    reader_framebuffer_clear(NULL, true);
    if (argc == 2) {
        FILE *f = fopen(argv[1], "wb");
        CHECK(f != NULL);
        CHECK(fprintf(f, "P4\n552 960\n") > 0);
        // Export portrait PBM for review; PBM uses black=1, unlike the panel.
        for (unsigned y = 0; y < 960; ++y) {
            for (unsigned x = 0; x < 552; x += 8) {
                uint8_t out = 0;
                for (unsigned bit = 0; bit < 8; ++bit) {
                    unsigned native_row = 551 - (x + bit);
                    bool white = (buffer[native_row * 120 + y / 8] & (0x80 >> (y % 8))) != 0;
                    if (!white) {
                        out |= (uint8_t)(0x80 >> bit);
                    }
                }
                CHECK(fputc(out, f) != EOF);
            }
        }
        CHECK(fclose(f) == 0);
    }
    puts("Framebuffer: corners, polarity, clipping, complete coverage, and canaries passed.");
    return 0;
}
