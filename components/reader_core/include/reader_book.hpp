#pragma once
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace reader {
inline int close_file(FILE *&file) {
    FILE *old = file;
    file = nullptr;
    return old ? fclose(old) : 0;
}
struct ScopedFile {
    FILE *&file;
    explicit ScopedFile(FILE *&f) : file(f) {}
    ~ScopedFile() {
        close_file(file);
    }
    ScopedFile(const ScopedFile &) = delete;
    ScopedFile &operator=(const ScopedFile &) = delete;
};
constexpr unsigned MaxEntries = 1024, MaxSpine = 256, MaxManifest = 512;
constexpr unsigned MaxPath = 255, MaxChapter = 2 * 1024 * 1024, MaxImage = 8 * 1024 * 1024;
struct Anchor {
    uint32_t spine = 0, offset = 0;
    bool operator==(const Anchor &b) const {
        return spine == b.spine && offset == b.offset;
    }
};
struct Unit {
    uint32_t cp = 0;
    uint8_t style = 0;
    std::string image;
};
struct XmlToken {
    bool tag = false, closing = false, empty = false;
    std::string name, text;
};
class Xml {
    FILE *file_;
    unsigned depth_ = 0, cdata_brackets_ = 0;
    bool cdata_ = false;

  public:
    bool failed = false;
    explicit Xml(FILE *f) : file_(f) {}
    bool next(XmlToken &token);
    static std::string attribute(const std::string &tag, const std::string &name);
};
std::string entities(const std::string &s);
std::string resolve(const std::string &base, const std::string &relative);
uint32_t crc(const void *data, size_t bytes, uint32_t previous = 0);
bool make_dirs(const std::string &path);
void cooperate();
class Zip {
    FILE *file_ = nullptr;
    uint32_t directory_ = 0, size_ = 0, count_ = 0;

  public:
    std::string error;
    uint32_t identity = 0;
    Zip() = default;
    ~Zip() {
        close();
    }
    Zip(const Zip &) = delete;
    Zip &operator=(const Zip &) = delete;
    bool open(const std::string &path);
    void close();
    bool extract(const std::string &name, const std::string &destination, unsigned cap);
};
class Book {
    Zip zip_;
    std::string cache_, rootfile_;
    std::array<bool, MaxSpine> checked_{};

  public:
    std::string error, title;
    uint32_t identity = 0;
    std::vector<std::string> spine, chapter_titles;
    bool open(const std::string &epub, const std::string &cache);
    void close() {
        zip_.close();
        spine.clear();
        chapter_titles.clear();
        checked_.fill(false);
        identity = 0;
    }
    std::string content(unsigned chapter);
    bool illustration(const std::string &name, std::string &path);
    bool read_unit(FILE *file, Unit &unit);
};
struct Progress {
    uint32_t book = 0, sequence = 0;
    Anchor anchor;
    uint32_t font = 24;
};
class Journal {
    std::string base_;

  public:
    explicit Journal(std::string base) : base_(base) {}
    bool load(uint32_t identity, Progress &out);
    bool save(Progress &value);
};
} // namespace reader
