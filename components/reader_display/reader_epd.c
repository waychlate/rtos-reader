// SE8350 protocol parameters verified against Waveshare EPD_5in0.cpp.
// See docs/display-bringup.md and third_party/Waveshare-NOTICE.txt for provenance.
#include "reader_epd.h"

#define TRY(expression)                                                                            \
    do {                                                                                           \
        reader_epd_result_t r = (expression);                                                      \
        if (r != READER_EPD_OK) {                                                                  \
            panel->initialized = false;                                                            \
            return r;                                                                              \
        }                                                                                          \
    } while (0)

static reader_epd_result_t command(reader_epd_t *panel, uint8_t code, const uint8_t *data,
                                   size_t size) {
    TRY(panel->io.write(panel->io.context, false, &code, 1));
    if (size != 0) {
        TRY(panel->io.write(panel->io.context, true, data, size));
    }
    return READER_EPD_OK;
}

static reader_epd_result_t wait_level(reader_epd_t *panel, bool level, uint32_t timeout) {
    uint64_t start = panel->io.now_ms(panel->io.context);
    for (;;) {
        bool high;
        TRY(panel->io.busy(panel->io.context, &high));
        if (high == level) {
            return READER_EPD_OK;
        }
        if (panel->io.now_ms(panel->io.context) - start >= timeout) {
            panel->initialized = false;
            return READER_EPD_TIMEOUT;
        }
        panel->io.delay_ms(panel->io.context, 1);
    }
}

static reader_epd_result_t address_window(reader_epd_t *panel) {
    const uint8_t x_window[] = {0x00, 0x00, 0xbf, 0x03}; // 0..959, pixels (not bytes)
    const uint8_t y_window[] = {0x27, 0x02, 0x00, 0x00}; // 551..0, decrement Y
    const uint8_t x_start[] = {0x00, 0x00};
    const uint8_t y_start[] = {0x27, 0x02};
    TRY(command(panel, 0x44, x_window, sizeof x_window));
    TRY(command(panel, 0x45, y_window, sizeof y_window));
    TRY(command(panel, 0x4e, x_start, sizeof x_start));
    TRY(command(panel, 0x4f, y_start, sizeof y_start));
    return READER_EPD_OK;
}

reader_epd_result_t reader_epd_init(reader_epd_t *panel, const reader_epd_io_t *io,
                                    uint32_t timeout_ms) {
    if (panel == NULL || io == NULL || io->write == NULL || io->reset == NULL || io->busy == NULL ||
        io->now_ms == NULL || io->delay_ms == NULL || timeout_ms == 0) {
        if (panel != NULL) {
            panel->initialized = false;
        }
        return READER_EPD_INVALID_ARGUMENT;
    }
    *panel = (reader_epd_t){.io = *io, .timeout_ms = timeout_ms};
    TRY(io->reset(io->context, true));
    io->delay_ms(io->context, 20);
    TRY(io->reset(io->context, false));
    io->delay_ms(io->context, 2);
    TRY(io->reset(io->context, true));
    io->delay_ms(io->context, 20);
    TRY(wait_level(panel, false, timeout_ms));
    TRY(command(panel, 0x12, NULL, 0)); // software reset
    io->delay_ms(io->context, 1);
    TRY(wait_level(panel, false, timeout_ms));
    const uint8_t temperature[] = {0x80};
    const uint8_t booster[] = {0xae, 0xc7, 0xc3, 0xc0, 0x80};
    const uint8_t driver[] = {0x27, 0x02, 0x02};
    const uint8_t entry[] = {0x01};
    const uint8_t border[] = {0x01};
    TRY(command(panel, 0x18, temperature, sizeof temperature));
    TRY(command(panel, 0x0c, booster, sizeof booster));
    TRY(command(panel, 0x01, driver, sizeof driver));
    TRY(command(panel, 0x11, entry, sizeof entry));
    TRY(address_window(panel));
    TRY(wait_level(panel, false, timeout_ms));
    TRY(command(panel, 0x3c, border, sizeof border));
    panel->initialized = true;
    return READER_EPD_OK;
}

reader_epd_result_t reader_epd_display_full(reader_epd_t *panel, const uint8_t *buffer,
                                            size_t size) {
    if (panel == NULL || buffer == NULL || size != READER_FRAMEBUFFER_BYTES) {
        return READER_EPD_INVALID_ARGUMENT;
    }
    if (!panel->initialized) {
        return READER_EPD_INVALID_STATE;
    }
    TRY(wait_level(panel, false, panel->timeout_ms));
    // Initialize both controller planes from the same host buffer (no second allocation).
    TRY(address_window(panel));
    TRY(command(panel, 0x24, buffer, size));
    TRY(address_window(panel));
    TRY(command(panel, 0x26, buffer, size));
    const uint8_t full[] = {0xf7};
    TRY(command(panel, 0x22, full, sizeof full));
    TRY(command(panel, 0x20, NULL, 0));
    // Detect a disconnected/stuck-low BUSY instead of immediately claiming success.
    TRY(wait_level(panel, true, 200));
    TRY(wait_level(panel, false, panel->timeout_ms));
    return READER_EPD_OK;
}

reader_epd_result_t reader_epd_sleep(reader_epd_t *panel) {
    if (panel == NULL) {
        return READER_EPD_INVALID_ARGUMENT;
    }
    if (!panel->initialized) {
        return READER_EPD_INVALID_STATE;
    }
    TRY(wait_level(panel, false, panel->timeout_ms));
    const uint8_t deep_sleep[] = {0x01};
    TRY(command(panel, 0x10, deep_sleep, sizeof deep_sleep));
    panel->io.delay_ms(panel->io.context, 100);
    panel->initialized = false; // reset/init required before another frame
    return READER_EPD_OK;
}

const char *reader_epd_result_name(reader_epd_result_t result) {
    switch (result) {
    case READER_EPD_OK:
        return "ok";
    case READER_EPD_INVALID_ARGUMENT:
        return "invalid argument";
    case READER_EPD_INVALID_STATE:
        return "panel requires reset/init";
    case READER_EPD_IO_ERROR:
        return "transport error";
    case READER_EPD_TIMEOUT:
        return "BUSY timeout";
    default:
        return "unknown panel error";
    }
}
