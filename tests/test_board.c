#include "reader_board.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "Failed line %d: %s\n", __LINE__, #condition);                         \
            exit(EXIT_FAILURE);                                                                    \
        }                                                                                          \
    } while (0)

int main(void) {
    // Synthetic assignments for validation only; not hardware defaults.
    const reader_board_config_t valid = {.gpio = {2, 3, 4, 5, 6, 7, 8, 9, 20, 21, -1}};
    reader_board_issue_t issue;
    CHECK(reader_board_validate(&valid, &issue) == READER_BOARD_OK);
    CHECK(issue.pin == READER_PIN_COUNT);
    CHECK(reader_board_validate(NULL, &issue) == READER_BOARD_INVALID_ARGUMENT);
    CHECK(reader_board_validate(NULL, NULL) == READER_BOARD_INVALID_ARGUMENT);
    CHECK(reader_board_validate(&valid, NULL) == READER_BOARD_OK);

    // The breadboard: no buttons, so input comes from the serial console.
    const reader_board_config_t no_buttons = {.gpio = {8, 10, 9, 20, 5, 4, 3, 2, -1, -1, -1}};
    CHECK(reader_board_validate(&no_buttons, &issue) == READER_BOARD_OK);

    for (int i = 0; i < READER_PIN_COUNT; ++i) {
        reader_board_config_t board = valid;
        board.gpio[i] = -1;
        if (i == READER_PIN_DISPLAY_POWER) {
            CHECK(reader_board_validate(&board, &issue) == READER_BOARD_OK);
            board.gpio[i] = 10;
            CHECK(reader_board_validate(&board, &issue) == READER_BOARD_OK);
        } else {
            CHECK(reader_board_validate(&board, &issue) == READER_BOARD_UNASSIGNED_PIN);
            CHECK(issue.pin == (reader_board_pin_t)i);
        }
        for (int pin = 18; pin <= 19; ++pin) {
            board.gpio[i] = pin;
            CHECK(reader_board_validate(&board, &issue) == READER_BOARD_USB_PIN);
            CHECK(issue.gpio == pin);
        }
        const int invalid[] = {-2, 0, 1, 11, 12, 17, 22, 100};
        for (unsigned j = 0; j < sizeof invalid / sizeof invalid[0]; ++j) {
            board.gpio[i] = invalid[j];
            CHECK(reader_board_validate(&board, &issue) == READER_BOARD_UNAVAILABLE_PIN);
        }
        for (int j = 0; j < i; ++j) {
            board.gpio[i] = valid.gpio[j];
            CHECK(reader_board_validate(&board, &issue) == READER_BOARD_DUPLICATE_PIN);
            CHECK(issue.pin == (reader_board_pin_t)i);
            CHECK(issue.conflicting_pin == (reader_board_pin_t)j);
        }
    }
    puts("Board validation: valid, unset, USB, unavailable, duplicate, and null cases passed.");
    return EXIT_SUCCESS;
}
