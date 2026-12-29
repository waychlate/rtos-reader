#include "reader_render.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MODULE_H
#include FT_SYSTEM_H
namespace reader {
void (*yield_hook)() = nullptr;
void cooperate() {
    if (yield_hook)
        yield_hook();
}
struct Font::Impl {
    size_t used = 0, peak = 0;
    static constexpr size_t cap = 96 * 1024, header = sizeof(std::max_align_t);
    FT_MemoryRec_ memory{};
    FT_Library library = nullptr;
    FT_Face face = nullptr;
    FT_StreamRec stream{};
    std::string directory;
    unsigned style = 99, pixels = 0;
    uint32_t last = 0xffffffff;
    bool present = false;
    static void *allocate(FT_Memory m, long bytes) {
        auto *s = (Impl *)m->user;
        if (bytes <= 0 || size_t(bytes) > cap - s->used)
            return nullptr;
        auto *p = (unsigned char *)malloc(header + size_t(bytes));
        if (!p)
            return nullptr;
        memcpy(p, &bytes, sizeof bytes);
        s->used += bytes;
        s->peak = std::max(s->peak, s->used);
        return p + header;
    }
    static void deallocate(FT_Memory m, void *block) {
        if (!block)
            return;
        auto *s = (Impl *)m->user;
        auto *p = (unsigned char *)block - header;
        long n;
        memcpy(&n, p, sizeof n);
        s->used -= n;
        free(p);
    }
    static void *resize(FT_Memory m, long old, long bytes, void *block) {
        if (bytes <= 0) {
            deallocate(m, block);
            return nullptr;
        }
        void *p = allocate(m, bytes);
        if (p) {
            if (block)
                memcpy(p, block, (size_t)std::min(old, bytes));
            deallocate(m, block);
        }
        return p;
    }
    static unsigned long read(FT_Stream s, unsigned long offset, unsigned char *buffer,
                              unsigned long count) {
        FILE *f = (FILE *)s->descriptor.pointer;
        if (!f || fseek(f, (long)offset, SEEK_SET))
            return count ? 0 : 1;
        return count ? (unsigned long)fread(buffer, 1, count, f) : 0;
    }
    static void close(FT_Stream s) {
        if (s->descriptor.pointer)
            fclose((FILE *)s->descriptor.pointer);
        s->descriptor.pointer = nullptr;
    }
    explicit Impl(std::string path) : directory(path) {
        memory.user = this;
        memory.alloc = allocate;
        memory.free = deallocate;
        memory.realloc = resize;
        if (FT_New_Library(&memory, &library) == 0)
            FT_Add_Default_Modules(library);
        FILE *f = fopen((directory + "/Bookerly.ttf").c_str(), "rb");
        present = f != nullptr;
        if (f)
            fclose(f);
    }
    void release() {
        if (face)
            FT_Done_Face(face);
        face = nullptr;
        style = 99;
        pixels = 0;
        last = 0xffffffff;
    }
    ~Impl() {
        release();
        if (library)
            FT_Done_Library(library);
    }
    bool select(unsigned requested, unsigned size, uint32_t cp) {
        requested &= 3;
        if (!library)
            return false;
        if (requested != style || !face) {
            release();
            static const char *names[] = {"Bookerly.ttf", "Bookerly Bold.ttf",
                                          "Bookerly Italic.ttf", "Bookerly Bold Italic.ttf"};
            FILE *f = fopen((directory + "/" + names[requested]).c_str(), "rb");
            if (!f && requested)
                f = fopen((directory + "/Bookerly.ttf").c_str(), "rb");
            if (!f) {
                present = false;
                return false;
            }
            if (fseek(f, 0, SEEK_END) || ftell(f) <= 0 || ftell(f) > 2 * 1024 * 1024) {
                fclose(f);
                return false;
            }
            stream = {};
            stream.size = (unsigned long)ftell(f);
            stream.descriptor.pointer = f;
            stream.read = read;
            stream.close = close;
            FT_Open_Args args{};
            args.flags = FT_OPEN_STREAM;
            args.stream = &stream;
            if (FT_Open_Face(library, &args, 0, &face)) {
                if (stream.descriptor.pointer)
                    close(&stream);
                face = nullptr;
                if (requested == 0)
                    present = false;
                return false;
            }
            style = requested;
        }
        if (pixels != size) {
            if (FT_Set_Pixel_Sizes(face, 0, size))
                return false;
            pixels = size;
            last = 0xffffffff;
        }
        if (cp != last) {
            if (!FT_Get_Char_Index(face, cp))
                return false;
            last = 0xffffffff;
            if (FT_Load_Char(face, cp, FT_LOAD_RENDER | FT_LOAD_TARGET_MONO | FT_LOAD_NO_HINTING))
                return false;
            last = cp;
        }
        return true;
    }
};
Font::Font(const std::string &path) : impl_(new (std::nothrow) Impl(path)) {}
Font::~Font() = default;
bool Font::available() const {
    return impl_ && impl_->present;
}
size_t Font::peak_bytes() const {
    return impl_ ? impl_->peak : 0;
}
void Font::release() {
    if (impl_)
        impl_->release();
}
// Compact original 5x7 uppercase/digit fallback. Lowercase remains readable as capitals.
static const uint8_t rows[36][7] = {
    {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30}, {14, 17, 16, 16, 16, 17, 14},
    {30, 17, 17, 17, 17, 17, 30}, {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16},
    {14, 17, 16, 23, 17, 17, 15}, {17, 17, 17, 31, 17, 17, 17}, {14, 4, 4, 4, 4, 4, 14},
    {7, 2, 2, 2, 18, 18, 12},     {17, 18, 20, 24, 20, 18, 17}, {16, 16, 16, 16, 16, 16, 31},
    {17, 27, 21, 21, 17, 17, 17}, {17, 25, 21, 19, 17, 17, 17}, {14, 17, 17, 17, 17, 17, 14},
    {30, 17, 17, 30, 16, 16, 16}, {14, 17, 17, 17, 21, 18, 13}, {30, 17, 17, 30, 20, 18, 17},
    {15, 16, 16, 14, 1, 1, 30},   {31, 4, 4, 4, 4, 4, 4},       {17, 17, 17, 17, 17, 17, 14},
    {17, 17, 17, 17, 17, 10, 4},  {17, 17, 17, 21, 21, 27, 17}, {17, 17, 10, 4, 10, 17, 17},
    {17, 17, 10, 4, 4, 4, 4},     {31, 1, 2, 4, 8, 16, 31},     {14, 17, 19, 21, 25, 17, 14},
    {4, 12, 4, 4, 4, 4, 14},      {14, 17, 1, 2, 4, 8, 31},     {30, 1, 1, 14, 1, 1, 30},
    {2, 6, 10, 18, 31, 2, 2},     {31, 16, 16, 30, 1, 1, 30},   {14, 16, 16, 30, 17, 17, 14},
    {31, 1, 2, 4, 8, 8, 8},       {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 1, 14}};
static uint32_t fallback(uint32_t cp) {
    if (cp >= 'a' && cp <= 'z')
        cp -= 32;
    if (cp == 0x2018 || cp == 0x2019)
        cp = '\'';
    if (cp == 0x201c || cp == 0x201d)
        cp = '"';
    if (cp == 0x2013 || cp == 0x2014)
        cp = '-';
    return cp;
}
int Font::advance(uint32_t cp, unsigned style, unsigned size) {
    if (impl_ && impl_->select(style, size, cp))
        return std::max(1, (int)(impl_->face->glyph->advance.x >> 6));
    return 6 * std::max(1u, size / 8);
}
void Font::glyph(uint8_t *frame, int x, int baseline, uint32_t cp, unsigned style, unsigned size) {
    if (!frame)
        return;
    if (impl_ && impl_->select(style, size, cp)) {
        FT_GlyphSlot g = impl_->face->glyph;
        const FT_Bitmap &b = g->bitmap;
        for (unsigned y = 0; y < b.rows; y++)
            for (unsigned xx = 0; xx < b.width; xx++) {
                const uint8_t *row = b.buffer + (b.pitch < 0 ? (b.rows - 1 - y) * (unsigned)-b.pitch
                                                             : y * (unsigned)b.pitch);
                bool black = b.pixel_mode == FT_PIXEL_MODE_MONO
                                 ? (row[xx / 8] & (0x80 >> (xx % 8))) != 0
                                 : row[xx] >= 128;
                if (black)
                    reader_framebuffer_pixel(frame, x + g->bitmap_left + (int)xx,
                                             baseline - g->bitmap_top + (int)y, true);
            }
        return;
    }
    cp = fallback(cp);
    if (cp == ' ')
        return;
    unsigned scale = std::max(1u, size / 8);
    int index = cp >= 'A' && cp <= 'Z'   ? (int)cp - 'A'
                : cp >= '0' && cp <= '9' ? 26 + (int)cp - '0'
                                         : -1;
    for (unsigned y = 0; y < 7; y++)
        for (unsigned xx = 0; xx < 5; xx++) {
            bool on = index >= 0                  ? (rows[index][y] & (16 >> xx)) != 0
                      : cp == '-'                 ? y == 3
                      : cp == '.'                 ? y == 6 && xx == 2
                      : cp == ','                 ? (y >= 5 && xx == 2)
                      : (cp == '\'' || cp == '"') ? (y < 2 && (xx == 1 || (cp == '"' && xx == 3)))
                                                  : ((y == 0 || y == 6 || xx == 0 || xx == 4));
            if (on)
                for (unsigned yy = 0; yy < scale; yy++)
                    for (unsigned xxx = 0; xxx < scale; xxx++)
                        reader_framebuffer_pixel(frame, x + xx * scale + xxx,
                                                 baseline - 7 * scale + y * scale + yy, true);
        }
}
void Font::text(uint8_t *frame, int x, int top, const std::string &text, unsigned size,
                unsigned style, int max_width) {
    unsigned pending = 0;
    uint32_t cp = 0;
    int at = x;
    unsigned count = 0;
    for (unsigned char c : text) {
        if (pending) {
            if ((c & 0xc0) != 0x80) {
                pending = 0;
                cp = '?';
            } else {
                cp = (cp << 6) | (c & 63);
                if (--pending)
                    continue;
            }
        } else if (c < 128)
            cp = c;
        else if ((c & 0xe0) == 0xc0) {
            cp = c & 31;
            pending = 1;
            continue;
        } else if ((c & 0xf0) == 0xe0) {
            cp = c & 15;
            pending = 2;
            continue;
        } else if ((c & 0xf8) == 0xf0) {
            cp = c & 7;
            pending = 3;
            continue;
        } else
            cp = '?';
        int width = advance(cp, style, size);
        if (at + width > x + max_width)
            break;
        glyph(frame, at, top + size, cp, style, size);
        at += width;
        if (++count % 128 == 0)
            cooperate();
    }
}
} // namespace reader
