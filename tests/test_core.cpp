#include "reader_render.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace reader;
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "core line %d: %s\n", __LINE__, #c);                                   \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)
int main(int argc, char **argv) {
    CHECK(argc == 2);
    std::string root = argv[1];
    CHECK(resolve("OPS/text/a.xhtml", "../images/p.png#abc") == "OPS/images/p.png");
    CHECK(resolve("OPS/text/a.xhtml", "../../../../escape").empty());
    CHECK(resolve("OPS/text/a.xhtml", "https://remote").empty());
    CHECK(resolve("", "%2fetc").empty());
    CHECK(entities("A &amp; B &#x2014;") == "A & B —");
    static std::array<uint8_t, READER_FRAMEBUFFER_BYTES> frame;
    Font font(root + "/fonts");
    CHECK(font.available());
    CHECK(font.advance('W', 0, 24) > font.advance('i', 0, 24));
    font.text(frame.data(), 24, 24, "Bookerly regular, italic and bold", 24);
    CHECK(font.advance('A', 1, 30) > 0 && font.advance('A', 2, 22) > 0);
    printf("FreeType peak allocation: %zu bytes (96 KiB cap)\n", font.peak_bytes());
    std::string error;
    CHECK(draw_image(root + "/image.png", frame.data(), error));
    CHECK(draw_image(root + "/image.jpg", frame.data(), error));
    for (int version = 2; version <= 3; version++) {
        Book book;
        CHECK(book.open(root + "/books/novel" + std::to_string(version) + ".epub",
                        root + "/reader/cache"));
        CHECK(book.spine.size() == 2 && book.spine[0] == "OPS/text/first.xhtml");
        CHECK(book.chapter_titles[0] == "The Beginning");
        Layout layout(book, font);
        Page page;
        CHECK(layout.render({0, 0}, 24, frame.data(), page));
        CHECK(page.next.offset > page.start.offset && !page.eof);
        Anchor first = page.start, next = page.next;
        CHECK(layout.render(next, 24, frame.data(), page));
        Anchor previous;
        CHECK(layout.previous(page.start, 24, previous));
        CHECK(previous == first || previous.offset == 0);
        bool image = false, end = false;
        Anchor at{0, 0};
        unsigned pages = 0;
        for (; pages < 100; pages++) {
            CHECK(layout.render(at, 24, frame.data(), page));
            image |= page.illustration;
            if (page.eof) {
                end = true;
                break;
            }
            CHECK(!(page.next == at));
            at = page.next;
        }
        CHECK(image && end);
        printf("EPUB%d: %u pages, illustrations and chapter navigation pass\n", version, pages + 1);
        CHECK(layout.render(next, 32, frame.data(), page));
        CHECK(page.start == next);
        Page boundary;
        CHECK(layout.render({1, 0}, 24, frame.data(), boundary));
        Anchor back;
        CHECK(layout.previous(boundary.start, 24, back));
        CHECK(back.spine == 0);
        Page preceding;
        CHECK(layout.render(back, 24, frame.data(), preceding));
        CHECK(preceding.next.spine == 1);
        Journal journal(root + "/reader/state");
        Progress p{book.identity, 0, first, 24};
        CHECK(journal.save(p));
        p.anchor = next;
        CHECK(journal.save(p));
        Progress got;
        CHECK(journal.load(book.identity, got));
        CHECK(got.anchor == next);
        char path[128];
        snprintf(path, sizeof path, "%s/reader/state/%08lx.%u", root.c_str(),
                 (unsigned long)book.identity, p.sequence & 1);
        FILE *bad = fopen(path, "wb");
        CHECK(bad);
        fwrite("bad", 1, 3, bad);
        fclose(bad);
        CHECK(journal.load(book.identity, got));
        CHECK(got.anchor == first);
    }
    for (unsigned i = 0; i < 24; i++) {
        Book again;
        CHECK(again.open(root + "/books/novel3.epub", root + "/reader/cache"));
        Layout l(again, font);
        Page p;
        CHECK(l.render({0, 0}, 18 + (i % 6) * 4, frame.data(), p));
    }
    puts("Book/font/PNG/JPEG/pagination/reflow/journal checks passed");
    return 0;
}
