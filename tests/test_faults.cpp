#include "reader_application.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace reader;
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "fault line %d: %s\n", __LINE__, #c);                                  \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)
int main(int argc, char **argv) {
    CHECK(argc == 2);
    std::string root = argv[1], bad = root + "/adversarial", cache = root + "/reader/cache";
    static std::array<uint8_t, READER_FRAMEBUFFER_BYTES> frame;
    Font font(root + "/fonts");
    for (auto name : {"invalid", "fixed", "too-many"}) {
        Book b;
        CHECK(!b.open(bad + "/" + name + ".epub", cache));
        CHECK(!b.error.empty());
    }
    for (auto name : {"missing", "corrupt", "oversized"}) {
        Book b;
        CHECK(b.open(bad + "/" + name + ".epub", cache));
        Layout l(b, font);
        Page page;
        CHECK(!l.render({0, 0}, 24, frame.data(), page));
        CHECK(!b.error.empty());
    }
    Book stored;
    CHECK(stored.open(bad + "/stored.epub", cache));
    Layout sl(stored, font);
    Page page;
    CHECK(sl.render({0, 0}, 24, frame.data(), page));
    Book placeholders;
    CHECK(placeholders.open(bad + "/placeholder.epub", cache));
    Layout pl(placeholders, font);
    Anchor at{0, 0};
    bool image = false;
    for (unsigned i = 0; i < 30; i++) {
        CHECK(pl.render(at, 24, frame.data(), page));
        if (page.illustration) {
            image = true;
            CHECK(placeholders.error.empty());
            break;
        }
        CHECK(!page.eof);
        at = page.next;
    }
    CHECK(image);
    std::string error;
    CHECK(!draw_image(bad + "/huge.png", frame.data(), error));
    error.clear();
    CHECK(!draw_image(bad + "/bad-crc.png", frame.data(), error));
    auto path = stored.content(0);
    CHECK(!path.empty());
    FILE *f = fopen(path.c_str(), "wb");
    CHECK(f);
    fwrite("bad", 1, 3, f);
    fclose(f);
    Book reopened;
    CHECK(reopened.open(bad + "/stored.epub", cache));
    CHECK(!reopened.content(0).empty()); // CRC/version cache rebuilt.
    auto missing_fonts = root + "/no-fonts";
    Font fallback(missing_fonts);
    CHECK(!fallback.available());
    CHECK(fallback.advance('A', 0, 24) > 0);
    fallback.text(frame.data(), 24, 24, "Recovery is readable", 24);
    FILE *xml = tmpfile();
    CHECK(xml);
    fputs("<!DOCTYPE x [<!ENTITY a SYSTEM 'file:///etc/passwd'>]><x/>", xml);
    rewind(xml);
    Xml reader(xml);
    XmlToken t;
    CHECK(!reader.next(t) && reader.failed);
    fclose(xml);
    xml = tmpfile();
    CHECK(xml);
    for (int i = 0; i < 10000; i++)
        fputs("<!-- comment -->", xml);
    fputs("<x a='quoted > value'/>", xml);
    rewind(xml);
    Xml comments(xml);
    CHECK(comments.next(t) && t.name == "x");
    CHECK(Xml::attribute(t.text, "a") == "quoted > value");
    fclose(xml);
    xml = tmpfile();
    CHECK(xml);
    fputs("<x><![CDATA[Hello <world> & text", xml);
    for (int i = 0; i < 2000; i++)
        fputc('a', xml);
    fputs("]]></x>", xml);
    rewind(xml);
    Xml cdata(xml);
    std::string raw;
    while (cdata.next(t))
        if (!t.tag)
            raw += t.text;
    CHECK(!cdata.failed && raw.size() == 2020 && raw.substr(0, 20) == "Hello <world> & text");
    fclose(xml);
    // Storage retry runs only after core file owners are released.
    struct Retry {
        unsigned calls = 0;
        bool ready = false;
    } retry;
    auto badbook = root + "/books/000-bad.epub";
    FILE *broken = fopen(badbook.c_str(), "wb");
    CHECK(broken);
    fputs("invalid", broken);
    fclose(broken);
    remove((root + "/reader/state/52454144.0").c_str());
    remove((root + "/reader/state/52454144.1").c_str());
    {
        Application app(root);
        CHECK(app.render(frame.data()));
        app.displayed(true);
        CHECK(app.event(READER_EVENT_HOLD_RIGHT));
        CHECK(app.render(frame.data()));
        app.displayed(true);
        CHECK(app.view() == View::Error);
        app.set_storage_retry(
            [](void *ctx) {
                auto *r = (Retry *)ctx;
                r->calls++;
                return r->ready;
            },
            &retry);
        CHECK(app.event(READER_EVENT_HOLD_RIGHT));
        CHECK(retry.calls == 1);
        CHECK(app.render(frame.data()));
        app.displayed(true);
        CHECK(app.message().find("SD unavailable") != std::string::npos);
        retry.ready = true;
        CHECK(app.event(READER_EVENT_HOLD_RIGHT));
        CHECK(retry.calls == 2);
        CHECK(app.render(frame.data()));
        app.displayed(true);
        CHECK(app.view() == View::Error); // Card recovered, but book still invalid.
    }
    remove(badbook.c_str());
    puts("Faults: bad ZIP/CRC/limits/fixed-layout/missing chapter, placeholder image, cache "
         "rebuild, fallback font, DTD rejection pass");
    return 0;
}
