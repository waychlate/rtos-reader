#pragma once

#include "reader_framebuffer.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    READER_EPD_OK,
    READER_EPD_INVALID_ARGUMENT,
    READER_EPD_INVALID_STATE,
    READER_EPD_IO_ERROR,
    READER_EPD_TIMEOUT
} reader_epd_result_t;

// Callbacks are synchronous. A successful write must have consumed the data.
// Keep one owner for this panel and its transport; these APIs are not reentrant.
typedef struct {
    void *context;
    reader_epd_result_t (*write)(void *context, bool data, const uint8_t *bytes, size_t size);
    reader_epd_result_t (*reset)(void *context, bool high);
    reader_epd_result_t (*busy)(void *context, bool *high);
    uint64_t (*now_ms)(void *context);
    void (*delay_ms)(void *context, uint32_t ms);
} reader_epd_io_t;

typedef struct {
    reader_epd_io_t io;
    uint32_t timeout_ms;
    bool initialized;
} reader_epd_t;

reader_epd_result_t reader_epd_init(reader_epd_t *panel, const reader_epd_io_t *io,
                                    uint32_t timeout_ms);
reader_epd_result_t reader_epd_display_full(reader_epd_t *panel, const uint8_t *buffer,
                                            size_t size);
reader_epd_result_t reader_epd_sleep(reader_epd_t *panel);
const char *reader_epd_result_name(reader_epd_result_t result);

#ifdef __cplusplus
}
#endif
