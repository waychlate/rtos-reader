#include "reader_book.hpp"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
namespace reader {
static std::string hex(uint32_t n) {
    char s[16];
    snprintf(s, sizeof s, "%08lx", (unsigned long)n);
    return s;
}
struct Item {
    std::string id, path, type, properties;
};
bool Book::open(const std::string &path, const std::string &cache) {
    checked_.fill(false);
    error.clear();
    spine.clear();
    chapter_titles.clear();
    title.clear();
    if (!zip_.open(path)) {
        error = zip_.error;
        return false;
    }
    identity = zip_.identity;
    cache_ = cache + "/" + hex(identity) + "-v2";
    if (!make_dirs(cache_)) {
        error = "Cannot create cache directory";
        return false;
    }
    auto temp = cache_ + "/metadata.xml";
    if (!zip_.extract("META-INF/container.xml", temp, 65536)) {
        error = zip_.error;
        return false;
    }
    FILE *f = fopen(temp.c_str(), "rb");
    if (!f) {
        error = "Cannot read container cache";
        return false;
    }
    ScopedFile metadata_file(f);
    Xml xml(f);
    XmlToken t;
    rootfile_.clear();
    while (xml.next(t))
        if (t.tag && t.name == "rootfile" && !t.closing) {
            rootfile_ = resolve("", Xml::attribute(t.text, "full-path"));
            break;
        }
    bool bad = xml.failed;
    close_file(f);
    if (bad || rootfile_.empty()) {
        error = "No valid EPUB rootfile";
        return false;
    }
    if (!zip_.extract(rootfile_, temp, 256 * 1024)) {
        error = zip_.error;
        return false;
    }
    f = fopen(temp.c_str(), "rb");
    if (!f) {
        error = "Cannot read package cache";
        return false;
    }
    Xml package(f);
    std::vector<Item> items;
    std::vector<std::string> refs;
    bool in_title = false, layout = false, fixed = false;
    std::string nav;
    while (package.next(t)) {
        if (!t.tag) {
            if (in_title && title.size() < 128)
                title += t.text.substr(0, 128 - title.size());
            if (layout && t.text.find("pre-paginated") != std::string::npos)
                fixed = true;
            continue;
        }
        if (t.name == "title")
            in_title = !t.closing;
        if (t.name == "meta") {
            layout = !t.closing && Xml::attribute(t.text, "property") == "rendition:layout";
            if (Xml::attribute(t.text, "name") == "fixed-layout" &&
                Xml::attribute(t.text, "content") == "true")
                fixed = true;
        }
        if (!t.closing && t.name == "item") {
            if (items.size() >= MaxManifest) {
                package.failed = true;
                break;
            }
            Item item{Xml::attribute(t.text, "id"),
                      resolve(rootfile_, Xml::attribute(t.text, "href")),
                      Xml::attribute(t.text, "media-type"), Xml::attribute(t.text, "properties")};
            if (item.id.size() > 128 || item.path.empty()) {
                package.failed = true;
                break;
            }
            if (item.properties.find("nav") != std::string::npos)
                nav = item.path;
            if (nav.empty() && item.type == "application/x-dtbncx+xml")
                nav = item.path;
            items.push_back(item);
        }
        if (!t.closing && t.name == "itemref") {
            if (refs.size() >= MaxSpine) {
                package.failed = true;
                break;
            }
            if (Xml::attribute(t.text, "properties").find("pre-paginated") != std::string::npos)
                fixed = true;
            if (Xml::attribute(t.text, "linear") != "no")
                refs.push_back(Xml::attribute(t.text, "idref"));
        }
    }
    bad = package.failed;
    close_file(f);
    if (bad || fixed || refs.empty()) {
        error = fixed ? "Fixed-layout EPUB is unsupported" : "Invalid or oversized EPUB package";
        return false;
    }
    for (auto &id : refs) {
        auto i =
            std::find_if(items.begin(), items.end(), [&](const Item &a) { return a.id == id; });
        if (i == items.end() || (i->type != "application/xhtml+xml" && i->type != "text/html")) {
            error = "Unsupported/missing spine document";
            return false;
        }
        spine.push_back(i->path);
        chapter_titles.push_back("Chapter " + std::to_string(spine.size()));
    }
    if (title.empty()) {
        auto slash = path.find_last_of('/');
        title = path.substr(slash == std::string::npos ? 0 : slash + 1);
    }
    if (!nav.empty() && zip_.extract(nav, temp, 256 * 1024)) {
        f = fopen(temp.c_str(), "rb");
        if (f) {
            Xml n(f);
            std::string label, link;
            bool capture = false;
            auto assign = [&]() {
                auto path = resolve(nav, link);
                for (size_t i = 0; i < spine.size(); i++)
                    if (spine[i] == path && !label.empty() &&
                        chapter_titles[i].find("Chapter ") == 0)
                        chapter_titles[i] = label.substr(0, 128);
            };
            while (n.next(t)) {
                if (t.tag) {
                    if (t.name == "a") {
                        if (!t.closing) {
                            link = Xml::attribute(t.text, "href");
                            label.clear();
                            capture = true;
                        } else {
                            capture = false;
                            assign();
                        }
                    }
                    if (t.name == "text")
                        capture = !t.closing;
                    if (t.name == "navPoint" && !t.closing)
                        label.clear();
                    if (t.name == "content" && !t.closing) {
                        link = Xml::attribute(t.text, "src");
                        assign();
                    }
                } else if (capture && label.size() < 128)
                    label += t.text.substr(0, 128 - label.size());
            }
            close_file(f);
        }
    }
    return true;
}
static bool write_unit(FILE *f, uint32_t cp, uint8_t style) {
    uint8_t b[5] = {(uint8_t)cp, (uint8_t)(cp >> 8), (uint8_t)(cp >> 16), (uint8_t)(cp >> 24),
                    style};
    return fwrite(b, 1, 5, f) == 5;
}
static bool cache_valid(const std::string &path, uint32_t identity, unsigned chapter) {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f)
        return false;
    bool ok = fseek(f, 0, SEEK_END) == 0;
    long size = ftell(f);
    if (size < 21 || size > 12 * 1024 * 1024)
        ok = false;
    uint32_t expected = 0, checksum = 0;
    uint8_t head[12] = {};
    if (ok) {
        fseek(f, 0, SEEK_SET);
        ok = fread(head, 1, 12, f) == 12 && !memcmp(head, "UNT2", 4);
        uint32_t id = 0, index = 0;
        memcpy(&id, head + 4, 4);
        memcpy(&index, head + 8, 4);
        ok = ok && id == identity && index == chapter;
        fseek(f, 0, SEEK_SET);
        std::array<uint8_t, 1024> b;
        long left = size - 4;
        while (ok && left) {
            size_t n = std::min(left, (long)b.size());
            ok = fread(b.data(), 1, n, f) == n;
            checksum = crc(b.data(), n, checksum);
            left -= n;
        }
        ok = ok && fread(&expected, 1, 4, f) == 4 && expected == checksum;
    }
    close_file(f);
    return ok;
}
std::string Book::content(unsigned chapter) {
    error.clear();
    if (chapter >= spine.size()) {
        error = "Chapter out of range";
        return {};
    }
    std::string path = cache_ + "/" + std::to_string(chapter) + ".units";
    if (checked_[chapter] || cache_valid(path, identity, chapter)) {
        checked_[chapter] = true;
        return path;
    }
    std::string input = cache_ + "/chapter.xhtml", temporary = path + ".tmp";
    if (!zip_.extract(spine[chapter], input, MaxChapter)) {
        error = zip_.error;
        return {};
    }
    FILE *in = fopen(input.c_str(), "rb"), *out = fopen(temporary.c_str(), "wb");
    if (!in || !out) {
        if (in)
            close_file(in);
        if (out)
            close_file(out);
        error = "Chapter cache I/O failed";
        return {};
    }
    bool ok = fwrite("UNT2", 1, 4, out) == 4 && fwrite(&identity, 1, 4, out) == 4 &&
              fwrite(&chapter, 1, 4, out) == 4;
    ScopedFile input_guard(in), output_guard(out);
    Xml xml(in);
    XmlToken t;
    uint8_t style = 0;
    bool skip = false, space = true;
    unsigned depth = 0;
    struct State {
        uint8_t style;
        bool skip;
    };
    std::array<State, 64> stack{};
    uint32_t code = 0;
    unsigned pending = 0;
    auto emit = [&](uint32_t cp) {
        if (cp == 0)
            return;
        if (cp == 160 || cp == 9 || cp == 10 || cp == 13)
            cp = ' ';
        if (cp == ' ' && space)
            return;
        space = cp == ' ';
        ok = ok && write_unit(out, cp, style);
    };
    auto newline = [&]() {
        ok = ok && write_unit(out, '\n', style);
        space = true;
    };
    unsigned tokens = 0;
    while (ok && xml.next(t)) {
        if (++tokens % 256 == 0)
            cooperate();
        if (t.tag) {
            bool block =
                t.name == "p" || t.name == "div" || t.name == "li" || t.name == "blockquote" ||
                (t.name.size() == 2 && t.name[0] == 'h' && t.name[1] >= '1' && t.name[1] <= '6');
            bool voidtag = t.empty || t.name == "img" || t.name == "br" || t.name == "hr" ||
                           t.name == "meta" || t.name == "link" || t.name == "input" ||
                           t.name == "wbr";
            if (t.closing) {
                if (block && !skip)
                    newline();
                if (depth) {
                    --depth;
                    style = stack[depth].style;
                    skip = stack[depth].skip;
                }
                continue;
            }
            if (block && !skip)
                newline();
            if (t.name == "br" && !skip)
                newline();
            if ((t.name == "img" || t.name == "svg") && !skip) {
                std::string image = t.name == "img"
                                        ? resolve(spine[chapter], Xml::attribute(t.text, "src"))
                                        : "unsupported.svg";
                if (image.empty())
                    image = "unsupported-image";
                uint16_t n = (uint16_t)image.size();
                ok = ok && write_unit(out, 0xffffffff, 0) && fwrite(&n, 1, 2, out) == 2 &&
                     fwrite(image.data(), 1, n, out) == n;
                space = true;
            }
            if (!voidtag) {
                if (depth == stack.size()) {
                    ok = false;
                    break;
                }
                stack[depth++] = {style, skip};
                if (t.name == "head" || t.name == "script" || t.name == "style" || t.name == "svg")
                    skip = true;
                if (t.name == "strong" || t.name == "b")
                    style |= 1;
                if (t.name == "em" || t.name == "i")
                    style |= 2;
                if (t.name.size() == 2 && t.name[0] == 'h' && isdigit((unsigned char)t.name[1]))
                    style |= 5;
            }
        } else if (!skip) {
            for (unsigned char c : t.text) {
                if (pending) {
                    if ((c & 0xc0) != 0x80) {
                        emit('?');
                        pending = 0;
                    } else {
                        code = (code << 6) | (c & 63);
                        if (--pending == 0)
                            emit(code);
                        continue;
                    }
                }
                if (c < 0x80)
                    emit(c);
                else if ((c & 0xe0) == 0xc0) {
                    code = c & 31;
                    pending = 1;
                } else if ((c & 0xf0) == 0xe0) {
                    code = c & 15;
                    pending = 2;
                } else if ((c & 0xf8) == 0xf0) {
                    code = c & 7;
                    pending = 3;
                } else
                    emit('?');
            }
        }
        if (ftell(out) > 12 * 1024 * 1024) {
            ok = false;
            break;
        }
    }
    if (pending)
        emit('?');
    ok = ok && !xml.failed && write_unit(out, 0, 0);
    close_file(in);
    if (fflush(out))
        ok = false;
    if (close_file(out))
        ok = false;
    if (ok) {
        out = fopen(temporary.c_str(), "rb");
        if (!out)
            ok = false;
        else {
            std::array<uint8_t, 1024> b;
            size_t n;
            uint32_t sum = 0;
            while ((n = fread(b.data(), 1, b.size(), out)))
                sum = crc(b.data(), n, sum);
            if (ferror(out))
                ok = false;
            close_file(out);
            out = fopen(temporary.c_str(), "ab");
            if (!out)
                ok = false;
            else {
                ok = ok && fwrite(&sum, 1, 4, out) == 4;
                if (close_file(out))
                    ok = false;
            }
        }
    }
    if (!ok || rename(temporary.c_str(), path.c_str())) {
        remove(temporary.c_str());
        error = "Invalid XHTML or unwritable chapter cache";
        return {};
    }
    checked_[chapter] = true;
    return path;
}
bool Book::read_unit(FILE *f, Unit &u) {
    u = {};
    uint8_t b[5];
    if (fread(b, 1, 5, f) != 5) {
        error = "Truncated content cache";
        return false;
    }
    u.cp = uint32_t(b[0]) | (uint32_t(b[1]) << 8) | (uint32_t(b[2]) << 16) | (uint32_t(b[3]) << 24);
    u.style = b[4];
    if (u.cp == 0)
        return false;
    if (u.cp == 0xffffffff) {
        uint16_t length = 0;
        if (fread(&length, 1, 2, f) != 2 || !length || length > MaxPath) {
            error = "Invalid image record";
            return false;
        }
        u.image.resize(length);
        if (fread(&u.image[0], 1, length, f) != length) {
            error = "Truncated image record";
            return false;
        }
    } else if (u.cp > 0x10ffff || (u.cp >= 0xd800 && u.cp <= 0xdfff)) {
        error = "Invalid Unicode content cache";
        return false;
    }
    return true;
}
bool Book::illustration(const std::string &name, std::string &path) {
    path = cache_ + "/image.bin";
    if (!zip_.extract(name, path, MaxImage)) {
        error = zip_.error;
        return false;
    }
    return true;
}
static bool decode_record(const std::string &path, uint32_t book, Progress &p) {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f)
        return false;
    uint32_t b[8] = {};
    bool ok = fread(b, 1, sizeof b, f) == sizeof b && fgetc(f) == EOF;
    close_file(f);
    if (!ok || b[0] != 0x314a4752 || b[1] != book || b[6] != 1 || b[7] != crc(b, 28) || b[5] < 16 ||
        b[5] > 40 || b[3] >= MaxSpine)
        return false;
    p = {b[1], b[2], {b[3], b[4]}, b[5]};
    return true;
}
bool Journal::load(uint32_t identity, Progress &p) {
    Progress a, b;
    auto prefix = base_ + "/" + hex(identity);
    bool aa = decode_record(prefix + ".0", identity, a),
         bb = decode_record(prefix + ".1", identity, b);
    if (!aa && !bb)
        return false;
    p = aa && (!bb || (int32_t)(a.sequence - b.sequence) > 0) ? a : b;
    return true;
}
bool Journal::save(Progress &p) {
    if (!make_dirs(base_))
        return false;
    Progress last;
    uint32_t seq = load(p.book, last) ? last.sequence + 1 : 1;
    uint32_t b[8] = {0x314a4752, p.book, seq, p.anchor.spine, p.anchor.offset, p.font, 1, 0};
    b[7] = crc(b, 28);
    auto path = base_ + "/" + hex(p.book) + "." + std::to_string(seq & 1);
    FILE *f = fopen(path.c_str(), "wb");
    if (!f)
        return false;
    bool ok = fwrite(b, 1, sizeof b, f) == sizeof b;
    if (fflush(f))
        ok = false;
    if (fsync(fileno(f)))
        ok = false;
    if (close_file(f))
        ok = false;
    if (ok)
        p.sequence = seq;
    return ok;
}
} // namespace reader
