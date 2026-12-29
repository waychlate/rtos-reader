#include "reader_gesture.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "gesture line %d\n", __LINE__);                                        \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)
static reader_event_t press(reader_gesture_t *s, unsigned mask, unsigned t) {
    reader_gesture_update(s, mask, t);
    return reader_gesture_update(s, mask, t + 30);
}
int main(void) {
    reader_gesture_t s = {0};
    CHECK(press(&s, 1, 100) == READER_EVENT_NONE);
    CHECK(press(&s, 0, 200) == READER_EVENT_LEFT);
    CHECK(reader_gesture_update(&s, 0, 300) == READER_EVENT_NONE);
    CHECK(press(&s, 2, 400) == READER_EVENT_NONE);
    CHECK(reader_gesture_update(&s, 2, 1030) == READER_EVENT_HOLD_RIGHT);
    CHECK(press(&s, 0, 1100) == READER_EVENT_NONE);
    s = (reader_gesture_t){0};
    press(&s, 1, 10);
    press(&s, 3, 100);
    CHECK(reader_gesture_update(&s, 3, 700) == READER_EVENT_NONE);
    CHECK(reader_gesture_update(&s, 3, 1330) == READER_EVENT_SLEEP);
    CHECK(reader_gesture_update(&s, 3, 1400) == READER_EVENT_NONE);
    press(&s, 0, 1500);
    CHECK(press(&s, 1, 1600) == READER_EVENT_WAKE);
    CHECK(press(&s, 0, 1700) == READER_EVENT_NONE);
    reader_gesture_update(&s, 0, 1800);
    press(&s, 1, 1900);
    CHECK(press(&s, 0, 2000) == READER_EVENT_LEFT);
    s = (reader_gesture_t){0};
    reader_gesture_update(&s, 1, 10);
    reader_gesture_update(&s, 0, 20);
    CHECK(reader_gesture_update(&s, 0, 100) == READER_EVENT_NONE);
    puts("gesture tap/hold/chord/wake/bounce checks passed");
    return 0;
}
