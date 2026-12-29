#include "reader_gesture.h"
#include <stddef.h>
reader_event_t reader_gesture_update(reader_gesture_t *s, uint8_t mask, uint64_t ms) {
    if (!s)
        return READER_EVENT_NONE;
    mask &= 3;
    if (mask != s->candidate) {
        s->candidate = mask;
        s->candidate_since = ms;
    }
    uint8_t previous = s->stable;
    if (ms - s->candidate_since >= 30)
        s->stable = s->candidate;
    if (s->gate) {
        if (s->stable == 0 && mask == 0)
            s->gate = false;
        return READER_EVENT_NONE;
    }
    if (s->sleeping) {
        if (s->stable) {
            s->sleeping = false;
            s->gate = true;
            return READER_EVENT_WAKE;
        }
        return READER_EVENT_NONE;
    }
    for (unsigned i = 0; i < 2; i++) {
        if ((s->stable & (1u << i)) && !(previous & (1u << i))) {
            s->down[i] = ms;
            s->held &= ~(1u << i);
        }
    }
    if (s->stable == 3 && !s->chord) {
        s->chord = true;
        s->chord_since = ms;
    }
    if (s->chord) {
        if (s->stable == 3 && !s->chord_sent && ms - s->chord_since >= 1200) {
            s->chord_sent = true;
            s->sleeping = true;
            s->gate = true;
            return READER_EVENT_SLEEP;
        }
        if (s->stable == 0 && mask == 0) {
            s->chord = false;
            s->chord_sent = false;
            s->held = 0;
        }
        return READER_EVENT_NONE;
    }
    for (unsigned i = 0; i < 2; i++) {
        uint8_t bit = 1u << i;
        if ((s->stable & bit) && !(s->held & bit) && ms - s->down[i] >= 600) {
            s->held |= bit;
            return i ? READER_EVENT_HOLD_RIGHT : READER_EVENT_HOLD_LEFT;
        }
        if ((previous & bit) && !(s->stable & bit) && !(s->held & bit))
            return i ? READER_EVENT_RIGHT : READER_EVENT_LEFT;
    }
    return READER_EVENT_NONE;
}
