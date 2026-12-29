#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {
    READER_EVENT_NONE,
    READER_EVENT_LEFT,
    READER_EVENT_RIGHT,
    READER_EVENT_HOLD_LEFT,
    READER_EVENT_HOLD_RIGHT,
    READER_EVENT_SLEEP,
    READER_EVENT_WAKE
} reader_event_t;
typedef struct {
    uint8_t candidate, stable, held;
    uint64_t candidate_since, down[2], chord_since;
    bool chord, chord_sent, gate, sleeping;
} reader_gesture_t;
// Input mask: bit 0 left, bit 1 right; 1 means physically pressed.
reader_event_t reader_gesture_update(reader_gesture_t *state, uint8_t mask, uint64_t ms);
#ifdef __cplusplus
}
#endif
