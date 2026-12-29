#include "reader_application.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
using namespace reader;
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "application line %d: %s\n", __LINE__, #c);                            \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)
int main(int argc, char **argv) {
    CHECK(argc == 2);
    std::string root = argv[1];
    remove((root + "/reader/state/52454144.0").c_str());
    remove((root + "/reader/state/52454144.1").c_str());
    static std::array<uint8_t, READER_FRAMEBUFFER_BYTES> frame;
    Application app(root);
    CHECK(app.library_size() == 2 && app.view() == View::Library);
    CHECK(app.render(frame.data()));
    uint32_t lent_crc = crc(frame.data(), frame.size());
    CHECK(!app.render(frame.data())); // Never mutate a lent framebuffer.
    CHECK(crc(frame.data(), frame.size()) == lent_crc);
    CHECK(!app.event(READER_EVENT_HOLD_RIGHT));
    CHECK(app.displayed(true));
    CHECK(app.view() == View::Reading);
    CHECK(app.render(frame.data()));
    app.displayed(true);
    Anchor first = app.position();
    CHECK(app.event(READER_EVENT_RIGHT));
    CHECK(app.render(frame.data()));
    CHECK(!app.event(READER_EVENT_RIGHT));
    CHECK(!app.event(READER_EVENT_RIGHT));
    CHECK(!app.event(READER_EVENT_LEFT));
    CHECK(app.displayed(true));
    CHECK(app.position() == first);
    CHECK(app.render(frame.data()));
    app.displayed(true);
    CHECK(app.position() == first);
    CHECK(app.event(READER_EVENT_RIGHT));
    CHECK(app.render(frame.data()));
    app.displayed(false);
    CHECK(app.position() == first);
    CHECK(app.event(READER_EVENT_RIGHT));
    CHECK(app.render(frame.data()));
    app.event(READER_EVENT_SLEEP);
    app.event(READER_EVENT_WAKE);
    app.displayed(true);
    CHECK(!app.sleeping());
    Anchor before = app.position();
    CHECK(!app.event(READER_EVENT_SLEEP));
    CHECK(app.sleeping());
    CHECK(!app.render(frame.data()));
    CHECK(!app.event(READER_EVENT_RIGHT));
    CHECK(app.position() == before);
    app.event(READER_EVENT_WAKE);
    CHECK(!app.sleeping());
    auto act = [&](reader_event_t e) {
        bool draw = app.event(e);
        if (draw) {
            CHECK(app.render(frame.data()));
            bool again = app.displayed(true);
            if (again) {
                CHECK(app.render(frame.data()));
                app.displayed(true);
            }
        }
    };
    act(READER_EVENT_HOLD_LEFT);
    CHECK(app.view() == View::Menu);
    act(READER_EVENT_RIGHT);
    act(READER_EVENT_RIGHT);
    act(READER_EVENT_RIGHT);
    act(READER_EVENT_HOLD_RIGHT);
    CHECK(app.view() == View::Sizes);
    act(READER_EVENT_RIGHT);
    act(READER_EVENT_HOLD_RIGHT);
    CHECK(app.view() == View::Reading && app.font_size() == 28);
    CHECK(app.position() == before);
    act(READER_EVENT_HOLD_RIGHT);
    act(READER_EVENT_RIGHT);
    act(READER_EVENT_HOLD_RIGHT);
    CHECK(app.position().spine == 1 && app.page().eof);
    CHECK(!app.event(READER_EVENT_RIGHT));
    Anchor saved = app.position();
    {
        Application resumed(root);
        CHECK(resumed.view() == View::Reading);
        CHECK(resumed.position() == saved && resumed.font_size() == 28);
        CHECK(resumed.render(frame.data()));
        resumed.displayed(true);
    }
    act(READER_EVENT_HOLD_LEFT);
    act(READER_EVENT_RIGHT);
    act(READER_EVENT_HOLD_RIGHT);
    CHECK(app.view() == View::Library);
    act(READER_EVENT_RIGHT);
    act(READER_EVENT_HOLD_RIGHT);
    CHECK(app.view() == View::Reading && app.position().spine == 0);
    puts("Application: menus, one-buffer ownership, pending turns, failure rollback, sleep/wake, "
         "font reflow, chapters and restart pass");
    return 0;
}
