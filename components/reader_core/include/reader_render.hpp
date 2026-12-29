#pragma once
#include "reader_book.hpp"
#include "reader_framebuffer.h"
#include <memory>
namespace reader {
extern void (*yield_hook)();
void cooperate();
class Font {
    struct Impl;
    std::unique_ptr<Impl> impl_;

  public:
    explicit Font(const std::string &directory);
    ~Font();
    bool available() const;
    size_t peak_bytes() const;
    void release();
    int advance(uint32_t cp, unsigned style, unsigned size);
    void glyph(uint8_t *frame, int x, int baseline, uint32_t cp, unsigned style, unsigned size);
    void text(uint8_t *frame, int x, int top, const std::string &text, unsigned size = 20,
              unsigned style = 0, int max_width = 504);
};
bool draw_image(const std::string &path, uint8_t *frame, std::string &error);
struct Page {
    Anchor start, next;
    bool eof = false, illustration = false;
};
class Layout {
    Book &book_;
    Font &font_;

  public:
    Layout(Book &book, Font &font) : book_(book), font_(font) {}
    bool render(Anchor start, unsigned size, uint8_t *frame, Page &page,
                const Anchor *stop = nullptr);
    bool previous(Anchor current, unsigned size, Anchor &out);
};
} // namespace reader
