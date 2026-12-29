#include "reader_render.hpp"
#include <algorithm>
#include <array>
#include <memory>
namespace reader {
using File = std::unique_ptr<FILE, int (*)(FILE *)>;
bool Layout::render(Anchor start, unsigned size, uint8_t *frame, Page &page, const Anchor *stop) {
    if (size < 16 || size > 40) {
        book_.error = "Font size outside limits";
        return false;
    }
    page = {start, start, false, false};
    if (frame)
        reader_framebuffer_clear(frame, false);
    int x = 24, y = 52, line_height = (int)size + 8;
    bool ink = false;
    unsigned work = 0;
    for (unsigned chapter = start.spine; chapter < book_.spine.size(); chapter++) {
        auto path = book_.content(chapter);
        if (path.empty())
            return false;
        File f(fopen(path.c_str(), "rb"), fclose);
        if (!f) {
            book_.error = "Cannot open content cache";
            return false;
        }
        unsigned position = chapter == start.spine && start.offset ? start.offset : 12;
        if (position < 12 || position >= 12 * 1024 * 1024 || fseek(f.get(), position, SEEK_SET)) {
            book_.error = "Invalid reading position";
            return false;
        }
        if (!ink)
            page.start = {chapter, position};
        for (;;) {
            uint32_t at = (uint32_t)ftell(f.get());
            if (stop && chapter == stop->spine && at >= stop->offset) {
                page.next = *stop;
                return true;
            }
            Unit unit;
            if (!book_.read_unit(f.get(), unit)) {
                if (!book_.error.empty())
                    return false;
                page.next = {chapter + 1, 0};
                page.eof = chapter + 1 == book_.spine.size();
                if (ink)
                    return true;
                break;
            }
            if (unit.cp == 0xffffffff) {
                if (ink) {
                    page.next = {chapter, at};
                    return true;
                }
                page.illustration = true;
                page.start = {chapter, at};
                page.next = {chapter, (uint32_t)ftell(f.get())};
                Unit peek;
                bool more = book_.read_unit(f.get(), peek);
                page.eof = !more && chapter + 1 == book_.spine.size();
                if (!book_.error.empty())
                    return false;
                if (frame) {
                    font_.release();
                    std::string image, error;
                    if (!book_.illustration(unit.image, image) ||
                        !draw_image(image, frame, error)) {
                        reader_framebuffer_clear(frame, false);
                        font_.text(frame, 24, 320, "Illustration unavailable", 24, 1);
                        font_.text(frame, 24, 370, error.empty() ? book_.error : error, 16);
                        book_.error.clear();
                    }
                }
                return true;
            }
            if (unit.cp == '\n') {
                if (ink) {
                    y += line_height;
                    x = 24;
                    line_height = (int)size + 8;
                }
                if (y + line_height > 900) {
                    page.next = {chapter, (uint32_t)ftell(f.get())};
                    return true;
                }
                continue;
            }
            if (unit.cp == ' ') {
                if (x > 24)
                    x += font_.advance(' ', 0, size);
                continue;
            }
            std::array<Unit, 128> word;
            unsigned count = 0;
            word[count++] = unit;
            while (count < word.size()) {
                uint32_t before = (uint32_t)ftell(f.get());
                if (stop && chapter == stop->spine && before >= stop->offset)
                    break;
                Unit next;
                if (!book_.read_unit(f.get(), next)) {
                    if (!book_.error.empty())
                        return false;
                    fseek(f.get(), before, SEEK_SET);
                    break;
                }
                if (next.cp == ' ' || next.cp == '\n' || next.cp == 0xffffffff) {
                    fseek(f.get(), before, SEEK_SET);
                    break;
                }
                word[count++] = next;
            }
            int width = 0, height = (int)size + 8;
            for (unsigned i = 0; i < count; i++) {
                unsigned pixels = size + ((word[i].style & 4) ? 4 : 0);
                width += font_.advance(word[i].cp, word[i].style, pixels);
                height = std::max(height, (int)pixels + 8);
            }
            if (width <= 504 && x > 24 && x + width > 528) {
                y += line_height;
                x = 24;
                line_height = (int)size + 8;
            }
            line_height = std::max(line_height, height);
            if (y + line_height > 900) {
                page.next = {chapter, at};
                return true;
            }
            for (unsigned i = 0; i < count; i++) {
                unsigned pixels = size + ((word[i].style & 4) ? 4 : 0);
                int advance = font_.advance(word[i].cp, word[i].style, pixels);
                if (x + advance > 528 && x > 24) {
                    y += line_height;
                    x = 24;
                    line_height = height;
                }
                if (y + line_height > 900) {
                    page.next = {chapter, at + i * 5};
                    return true;
                }
                font_.glyph(frame, x, y + (int)pixels, word[i].cp, word[i].style, pixels);
                x += advance;
                ink = true;
                if (++work % 256 == 0)
                    cooperate();
            }
        }
    }
    page.eof = true;
    page.next = {static_cast<uint32_t>(book_.spine.size()), 0};
    return true;
}
bool Layout::previous(Anchor current, unsigned size, Anchor &out) {
    if (current.spine >= book_.spine.size())
        return false;
    unsigned chapter = current.spine;
    if (current.offset <= 12) {
        if (chapter == 0) {
            out = {0, 0};
            return true;
        }
        chapter--;
        current = {chapter, 0xffffffff};
    }
    Anchor cursor{chapter, 0}, last = cursor;
    for (unsigned i = 0; i < 8192; i++) {
        Page page;
        if (!render(cursor, size, nullptr, page))
            return false;
        if (page.next.spine > chapter || page.next.offset >= current.offset || page.eof) {
            out = last;
            return true;
        }
        if (page.next == cursor) {
            book_.error = "Pagination made no progress";
            return false;
        }
        last = page.next;
        cursor = page.next;
    }
    book_.error = "Chapter pagination limit";
    return false;
}
} // namespace reader
