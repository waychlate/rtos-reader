#include "reader_epd.h"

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

typedef struct {
    uint64_t time;
    unsigned writes;
    unsigned fail_write;
    unsigned planes;
    unsigned resets;
    uint32_t delays[8];
    unsigned delay_count;
    uint8_t command;
    uint8_t x_window[4];
    uint8_t y_window[4];
    uint8_t x_start[2];
    uint8_t y_start[2];
    bool refresh;
    uint64_t refresh_start;
    int force_busy; // -1 normal, 0 stuck low, 1 stuck high
    bool hold_refresh_busy;
    bool fail_busy;
    bool fail_reset;
    const uint8_t *expected_frame;
} fake_t;

static reader_epd_result_t write_bytes(void *context, bool data, const uint8_t *bytes,
                                       size_t size) {
    fake_t *f = context;
    CHECK(bytes != NULL && size > 0);
    ++f->writes;
    if (f->fail_write == f->writes) {
        return READER_EPD_IO_ERROR;
    }
    if (!data) {
        CHECK(size == 1);
        f->command = bytes[0];
        if (f->command == 0x20) {
            f->refresh = true;
            f->refresh_start = f->time;
        }
    } else if (f->command == 0x24 || f->command == 0x26) {
        CHECK(size == READER_FRAMEBUFFER_BYTES);
        CHECK(bytes == f->expected_frame); // Both planes must use the single caller buffer.
        ++f->planes;
    } else if (f->command == 0x44) {
        CHECK(size == 4);
        memcpy(f->x_window, bytes, size);
    } else if (f->command == 0x45) {
        CHECK(size == 4);
        memcpy(f->y_window, bytes, size);
    } else if (f->command == 0x4e) {
        CHECK(size == 2);
        memcpy(f->x_start, bytes, size);
    } else if (f->command == 0x4f) {
        CHECK(size == 2);
        memcpy(f->y_start, bytes, size);
    } else if (f->command == 0x22) {
        CHECK(size == 1 && bytes[0] == 0xf7); // Full-refresh mode, never partial.
    } else if (f->command == 0x10) {
        CHECK(size == 1 && bytes[0] == 1);
    }
    return READER_EPD_OK;
}

static reader_epd_result_t reset(void *context, bool high) {
    fake_t *f = context;
    CHECK(high == (f->resets % 2 == 0));
    ++f->resets;
    return f->fail_reset ? READER_EPD_IO_ERROR : READER_EPD_OK;
}

static reader_epd_result_t busy(void *context, bool *high) {
    fake_t *f = context;
    if (f->fail_busy) {
        return READER_EPD_IO_ERROR;
    }
    *high = f->force_busy >= 0
                ? f->force_busy != 0
                : f->refresh && (f->hold_refresh_busy || f->time - f->refresh_start < 25);
    return READER_EPD_OK;
}

static uint64_t now(void *context) {
    return ((fake_t *)context)->time;
}
static void delay(void *context, uint32_t ms) {
    fake_t *f = context;
    if (f->delay_count < 8) {
        f->delays[f->delay_count] = ms;
    }
    ++f->delay_count;
    f->time += ms;
}

static reader_epd_io_t io_for(fake_t *f) {
    return (reader_epd_io_t){.context = f,
                             .write = write_bytes,
                             .reset = reset,
                             .busy = busy,
                             .now_ms = now,
                             .delay_ms = delay};
}

static void start(fake_t *f, reader_epd_t *panel) {
    *f = (fake_t){.force_busy = -1};
    reader_epd_io_t io = io_for(f);
    CHECK(reader_epd_init(panel, &io, 100) == READER_EPD_OK);
}

int main(void) {
    static uint8_t frame[READER_FRAMEBUFFER_BYTES];
    fake_t f;
    reader_epd_t panel;
    start(&f, &panel);
    unsigned init_writes = f.writes;
    CHECK(f.resets == 3);
    CHECK(f.delays[0] == 20 && f.delays[1] == 2 && f.delays[2] == 20);
    CHECK(memcmp(f.x_window, (uint8_t[]){0, 0, 0xbf, 3}, 4) == 0);
    CHECK(memcmp(f.y_window, (uint8_t[]){0x27, 2, 0, 0}, 4) == 0);
    CHECK(memcmp(f.x_start, (uint8_t[]){0, 0}, 2) == 0);
    CHECK(memcmp(f.y_start, (uint8_t[]){0x27, 2}, 2) == 0);
    f.expected_frame = frame;
    CHECK(reader_epd_display_full(&panel, frame, sizeof frame) == READER_EPD_OK);
    unsigned display_writes = f.writes - init_writes;
    CHECK(f.planes == 2 && f.time >= f.refresh_start + 25);
    CHECK(reader_epd_sleep(&panel) == READER_EPD_OK);
    CHECK(!panel.initialized && f.command == 0x10);
    CHECK(reader_epd_display_full(&panel, frame, sizeof frame) == READER_EPD_INVALID_STATE);
    CHECK(reader_epd_sleep(&panel) == READER_EPD_INVALID_STATE);

    for (unsigned i = 1; i <= init_writes; ++i) {
        f = (fake_t){.force_busy = -1, .fail_write = i};
        reader_epd_io_t io = io_for(&f);
        CHECK(reader_epd_init(&panel, &io, 100) == READER_EPD_IO_ERROR);
        CHECK(!panel.initialized);
    }
    for (unsigned i = 1; i <= display_writes; ++i) {
        start(&f, &panel);
        f.expected_frame = frame;
        f.fail_write = f.writes + i;
        CHECK(reader_epd_display_full(&panel, frame, sizeof frame) == READER_EPD_IO_ERROR);
        CHECK(!panel.initialized);
    }
    f = (fake_t){.force_busy = 1};
    reader_epd_io_t io = io_for(&f);
    CHECK(reader_epd_init(&panel, &io, 100) == READER_EPD_TIMEOUT);
    CHECK(f.time == 142 && !panel.initialized);
    start(&f, &panel);
    f.force_busy = 1;
    uint64_t t = f.time;
    CHECK(reader_epd_display_full(&panel, frame, sizeof frame) == READER_EPD_TIMEOUT);
    CHECK(f.time - t == 100);
    start(&f, &panel);
    f.expected_frame = frame;
    f.force_busy = 0;
    t = f.time;
    CHECK(reader_epd_display_full(&panel, frame, sizeof frame) == READER_EPD_TIMEOUT);
    CHECK(f.time - t == 200 && !panel.initialized);
    start(&f, &panel);
    f.expected_frame = frame;
    f.hold_refresh_busy = true;
    t = f.time;
    CHECK(reader_epd_display_full(&panel, frame, sizeof frame) == READER_EPD_TIMEOUT);
    CHECK(f.time - t == 100 && !panel.initialized);
    for (unsigned i = 1; i <= 2; ++i) {
        start(&f, &panel);
        f.fail_write = f.writes + i;
        CHECK(reader_epd_sleep(&panel) == READER_EPD_IO_ERROR);
        CHECK(!panel.initialized);
    }
    start(&f, &panel);
    f.fail_busy = true;
    CHECK(reader_epd_sleep(&panel) == READER_EPD_IO_ERROR);
    CHECK(!panel.initialized);
    f = (fake_t){.force_busy = -1, .fail_reset = true};
    io = io_for(&f);
    CHECK(reader_epd_init(&panel, &io, 100) == READER_EPD_IO_ERROR);
    CHECK(reader_epd_init(NULL, &io, 100) == READER_EPD_INVALID_ARGUMENT);
    CHECK(reader_epd_init(&panel, NULL, 100) == READER_EPD_INVALID_ARGUMENT);
    CHECK(reader_epd_init(&panel, &io, 0) == READER_EPD_INVALID_ARGUMENT);
    io.write = NULL;
    CHECK(reader_epd_init(&panel, &io, 100) == READER_EPD_INVALID_ARGUMENT);
    CHECK(reader_epd_display_full(NULL, frame, sizeof frame) == READER_EPD_INVALID_ARGUMENT);
    CHECK(reader_epd_display_full(&panel, NULL, sizeof frame) == READER_EPD_INVALID_ARGUMENT);
    CHECK(reader_epd_display_full(&panel, frame, sizeof frame - 1) == READER_EPD_INVALID_ARGUMENT);
    CHECK(reader_epd_sleep(NULL) == READER_EPD_INVALID_ARGUMENT);
    puts("Panel: addressing, single-buffer planes, refresh/sleep, all write faults, BUSY timeouts "
         "passed.");
    return 0;
}
