#include "reader_book.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <reader_miniz.h>
#include <sys/stat.h>
#include <unistd.h>

namespace reader {
uint32_t crc(const void *data, size_t bytes, uint32_t previous) {
    return (uint32_t)reader_mz_crc32(previous, (const unsigned char *)data, bytes);
}
static uint16_t u16(const uint8_t *p) {
    return p[0] | (uint16_t(p[1]) << 8);
}
static uint32_t u32(const uint8_t *p) {
    return u16(p) | (uint32_t(u16(p + 2)) << 16);
}
bool make_dirs(const std::string &path) {
    if (path.empty())
        return false;
    for (size_t i = 1; i <= path.size(); i++)
        if (i == path.size() || path[i] == '/') {
            auto p = path.substr(0, i);
            if (mkdir(p.c_str(), 0775) != 0 && errno != EEXIST)
                return false;
        }
    return true;
}
static void utf8(std::string &out, uint32_t c) {
    if (c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff))
        c = '?';
    if (c < 0x80)
        out += char(c);
    else if (c < 0x800) {
        out += char(0xc0 | (c >> 6));
        out += char(0x80 | (c & 63));
    } else if (c < 0x10000) {
        out += char(0xe0 | (c >> 12));
        out += char(0x80 | ((c >> 6) & 63));
        out += char(0x80 | (c & 63));
    } else {
        out += char(0xf0 | (c >> 18));
        out += char(0x80 | ((c >> 12) & 63));
        out += char(0x80 | ((c >> 6) & 63));
        out += char(0x80 | (c & 63));
    }
}
std::string entities(const std::string &s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '&') {
            o += s[i];
            continue;
        }
        size_t end = s.find(';', i + 1);
        if (end == std::string::npos || end - i > 16) {
            o += '&';
            continue;
        }
        auto n = s.substr(i + 1, end - i - 1);
        uint32_t c = '?';
        if (n == "amp")
            c = '&';
        else if (n == "lt")
            c = '<';
        else if (n == "gt")
            c = '>';
        else if (n == "quot")
            c = '"';
        else if (n == "apos")
            c = '\'';
        else if (n == "nbsp")
            c = ' ';
        else if (n == "mdash")
            c = 0x2014;
        else if (n == "ndash")
            c = 0x2013;
        else if (n == "hellip")
            c = 0x2026;
        else if (n == "lsquo")
            c = 0x2018;
        else if (n == "rsquo")
            c = 0x2019;
        else if (n == "ldquo")
            c = 0x201c;
        else if (n == "rdquo")
            c = 0x201d;
        else if (!n.empty() && n[0] == '#') {
            char *tail = nullptr;
            auto number = n.substr(n.size() > 1 && (n[1] == 'x' || n[1] == 'X') ? 2 : 1);
            unsigned long v = strtoul(number.c_str(), &tail,
                                      n.size() > 1 && (n[1] == 'x' || n[1] == 'X') ? 16 : 10);
            if (tail && *tail == 0 && v <= 0x10ffff)
                c = (uint32_t)v;
        }
        utf8(o, c);
        i = end;
    }
    return o;
}
bool Xml::next(XmlToken &t) {
again:
    t = {};
    if (cdata_) {
        while (t.text.size() < 512) {
            int value = fgetc(file_);
            if (value == EOF) {
                failed = true;
                return false;
            }
            if (value == ']') {
                if (cdata_brackets_ == 2)
                    t.text += ']';
                else
                    cdata_brackets_++;
            } else {
                if (value == '>' && cdata_brackets_ == 2) {
                    cdata_ = false;
                    cdata_brackets_ = 0;
                    if (t.text.empty())
                        goto again;
                    return true;
                }
                while (cdata_brackets_) {
                    t.text += ']';
                    cdata_brackets_--;
                }
                t.text += char(value);
            }
        }
        return true;
    }
    int c = fgetc(file_);
    if (c == EOF)
        return false;
    if (c != '<') {
        t.text += char(c);
        while (t.text.size() < 512 && (c = fgetc(file_)) != EOF) {
            if (c == '<') {
                ungetc(c, file_);
                break;
            }
            t.text += char(c);
        }
        // Keep an entity together across text chunks, but never allow unbounded input.
        size_t a = t.text.rfind('&');
        if (a != std::string::npos && t.text.find(';', a) == std::string::npos) {
            for (unsigned i = 0; i < 16 && (c = fgetc(file_)) != EOF; i++) {
                if (c == '<') {
                    ungetc(c, file_);
                    break;
                }
                t.text += char(c);
                if (c == ';')
                    break;
            }
        }
        t.text = entities(t.text);
        return true;
    }
    t.tag = true;
    char quote = 0;
    while ((c = fgetc(file_)) != EOF) {
        if (t.text.size() >= 2048) {
            failed = true;
            return false;
        }
        if (c == '>' && !quote)
            break;
        t.text += char(c);
        if (quote) {
            if (c == quote)
                quote = 0;
        } else if (c == '\'' || c == '"')
            quote = char(c);
        if (t.text == "![CDATA[") {
            cdata_ = true;
            cdata_brackets_ = 0;
            goto again;
        }
        // XML comments can contain '>'; consume until the actual terminator.
        if (t.text == "!--") {
            std::string tail;
            unsigned length = 0;
            while ((c = fgetc(file_)) != EOF && ++length <= 65536) {
                tail += char(c);
                if (tail.size() > 3)
                    tail.erase(0, 1);
                if (tail == "-->")
                    goto again;
            }
            failed = true;
            return false;
        }
    }
    if (c == EOF) {
        failed = true;
        return false;
    }
    if (!t.text.empty() && t.text[0] == '?')
        goto again;
    if (!t.text.empty() && t.text[0] == '!') {
        // Never expand external or custom entities. Plain XHTML DOCTYPE is tolerated.
        if (t.text.find('[') != std::string::npos) {
            failed = true;
            return false;
        }
        goto again;
    }
    t.closing = !t.text.empty() && t.text[0] == '/';
    size_t start = t.closing ? 1 : 0, end = start;
    while (end < t.text.size() && !isspace((unsigned char)t.text[end]) && t.text[end] != '/')
        end++;
    t.name = t.text.substr(start, end - start);
    auto colon = t.name.find(':');
    if (colon != std::string::npos)
        t.name = t.name.substr(colon + 1);
    t.empty = !t.text.empty() && t.text.back() == '/';
    if (t.closing) {
        if (depth_)
            depth_--;
    } else if (!t.empty && t.name != "br" && t.name != "img" && t.name != "hr") {
        if (++depth_ > 64) {
            failed = true;
            return false;
        }
    }
    return true;
}
std::string Xml::attribute(const std::string &s, const std::string &name) {
    size_t i = s.find_first_of(" \t\r\n");
    if (i == std::string::npos)
        return {};
    while (i < s.size()) {
        while (i < s.size() && isspace((unsigned char)s[i]))
            i++;
        size_t begin = i;
        while (i < s.size() && !isspace((unsigned char)s[i]) && s[i] != '=' && s[i] != '/')
            i++;
        auto key = s.substr(begin, i - begin);
        while (i < s.size() && isspace((unsigned char)s[i]))
            i++;
        if (i >= s.size() || s[i] != '=') {
            if (i == begin)
                i++;
            continue;
        }
        i++;
        while (i < s.size() && isspace((unsigned char)s[i]))
            i++;
        if (i >= s.size() || (s[i] != '\'' && s[i] != '"'))
            return {};
        char q = s[i++];
        begin = i;
        while (i < s.size() && s[i] != q)
            i++;
        if (i == s.size())
            return {};
        auto value = s.substr(begin, i - begin);
        i++;
        if (key == name)
            return entities(value);
    }
    return {};
}
std::string resolve(const std::string &base, const std::string &relative) {
    if (relative.empty() || relative[0] == '/' || relative.find(':') != std::string::npos ||
        relative.find('\\') != std::string::npos)
        return {};
    std::string clean;
    for (size_t i = 0; i < relative.size() && relative[i] != '#' && relative[i] != '?'; i++) {
        unsigned char c = relative[i];
        if (c == '%') {
            if (i + 2 >= relative.size() || !isxdigit((unsigned char)relative[i + 1]) ||
                !isxdigit((unsigned char)relative[i + 2]))
                return {};
            c = (unsigned char)strtoul(relative.substr(i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        }
        if (c == 0 || c == '\\' || c == ':' || c < 32)
            return {};
        clean += char(c);
    }
    if (!clean.empty() && clean[0] == '/')
        return {};
    if (clean.empty() && relative[0] == '#')
        return base;
    std::string joined =
        base.substr(0,
                    base.find_last_of('/') == std::string::npos ? 0 : base.find_last_of('/') + 1) +
        clean;
    std::vector<std::string> parts;
    size_t at = 0;
    while (at <= joined.size()) {
        size_t end = joined.find('/', at);
        if (end == std::string::npos)
            end = joined.size();
        auto p = joined.substr(at, end - at);
        if (p == "..") {
            if (parts.empty())
                return {};
            parts.pop_back();
        } else if (!p.empty() && p != ".")
            parts.push_back(p);
        at = end + 1;
    }
    std::string out;
    for (auto &p : parts) {
        if (!out.empty())
            out += '/';
        out += p;
    }
    return out.size() <= MaxPath ? out : std::string{};
}
void Zip::close() {
    if (file_)
        fclose(file_);
    file_ = nullptr;
}
bool Zip::open(const std::string &path) {
    close();
    error.clear();
    file_ = fopen(path.c_str(), "rb");
    if (!file_) {
        error = "Cannot open EPUB";
        return false;
    }
    if (fseek(file_, 0, SEEK_END) || ftell(file_) < 22 || ftell(file_) > 128 * 1024 * 1024) {
        error = "EPUB file size limit";
        close();
        return false;
    }
    size_ = (uint32_t)ftell(file_);
    bool found = false;
    uint8_t e[22];
    for (uint32_t back = 22; back <= std::min<uint32_t>(size_, 65557u); back++) {
        fseek(file_, size_ - back, SEEK_SET);
        if (fread(e, 1, 22, file_) != 22)
            break;
        if (u32(e) == 0x06054b50 && u16(e + 20) == back - 22) {
            found = true;
            break;
        }
    }
    if (!found || u16(e + 4) || u16(e + 6) || u16(e + 8) != u16(e + 10)) {
        error = "Invalid or multi-disk ZIP";
        close();
        return false;
    }
    count_ = u16(e + 10);
    directory_ = u32(e + 16);
    uint32_t bytes = u32(e + 12);
    if (count_ == 0 || count_ > MaxEntries || directory_ > size_ || bytes > size_ - directory_) {
        error = "ZIP directory limit";
        close();
        return false;
    }
    identity = 0;
    std::array<uint8_t, 1024> block; // Content identity changes even if filenames don't.
    fseek(file_, 0, SEEK_SET);
    size_t n;
    unsigned blocks = 0;
    while ((n = fread(block.data(), 1, block.size(), file_))) {
        identity = crc(block.data(), n, identity);
        if (++blocks % 64 == 0)
            cooperate();
    }
    if (ferror(file_)) {
        error = "EPUB read failed";
        close();
        return false;
    }
    return true;
}
bool Zip::extract(const std::string &name, const std::string &dest, unsigned cap) {
    error.clear();
    if (!file_ || name.empty() || name.size() > MaxPath) {
        error = "Invalid resource path";
        return false;
    }
    uint32_t position = directory_;
    uint8_t header[46];
    bool found = false;
    uint32_t compressed = 0, expanded = 0, expected = 0, local = 0;
    uint16_t method = 0;
    for (unsigned i = 0; i < count_; i++) {
        if (position > size_ - 46 || fseek(file_, position, SEEK_SET) ||
            fread(header, 1, 46, file_) != 46 || u32(header) != 0x02014b50)
            break;
        uint16_t length = u16(header + 28), extra = u16(header + 30), comment = u16(header + 32);
        uint64_t next = uint64_t(position) + 46 + length + extra + comment;
        if (next > size_)
            break;
        if (length <= MaxPath) {
            char entry[256] = {0};
            if (fread(entry, 1, length, file_) != length)
                break;
            if (name.size() == length && !memcmp(entry, name.data(), length)) {
                if (u16(header + 8) & 1) {
                    error = "Encrypted resources are unsupported";
                    return false;
                }
                compressed = u32(header + 20);
                expanded = u32(header + 24);
                expected = u32(header + 16);
                local = u32(header + 42);
                method = u16(header + 10);
                found = true;
                break;
            }
        }
        position = (uint32_t)next;
    }
    if (!found) {
        error = "Missing EPUB resource: " + name;
        return false;
    }
    if (expanded > cap || (method != 0 && method != 8) || local > size_ - 30) {
        error = "Unsupported/oversized ZIP entry";
        return false;
    }
    uint8_t h[30];
    fseek(file_, local, SEEK_SET);
    if (fread(h, 1, 30, file_) != 30 || u32(h) != 0x04034b50 || u16(h + 8) != method ||
        (u16(h + 6) & 1)) {
        error = "Invalid ZIP local header";
        return false;
    }
    uint64_t start = uint64_t(local) + 30 + u16(h + 26) + u16(h + 28);
    if (start > size_ || compressed > size_ - start) {
        error = "Truncated ZIP entry";
        return false;
    }
    fseek(file_, (long)start, SEEK_SET);
    FILE *out = fopen(dest.c_str(), "wb");
    if (!out) {
        error = "Cannot create SD cache";
        return false;
    }
    reader_mz_stream stream = {};
    bool inflate = method == 8, ok = true;
    if (inflate && reader_mz_inflateInit2(&stream, -15) != MZ_OK)
        ok = false;
    std::array<uint8_t, 1024> input, output;
    uint32_t remaining = compressed, total = 0, checksum = 0;
    int status = MZ_OK;
    unsigned blocks = 0;
    while (ok && (remaining || stream.avail_in || (inflate && status != MZ_STREAM_END))) {
        if (++blocks % 32 == 0)
            cooperate();
        if (!stream.avail_in && remaining) {
            size_t n = std::min(remaining, (uint32_t)input.size());
            if (fread(input.data(), 1, n, file_) != n) {
                ok = false;
                break;
            }
            remaining -= n;
            stream.next_in = input.data();
            stream.avail_in = (unsigned)n;
        }
        unsigned produced;
        if (inflate) {
            stream.next_out = output.data();
            stream.avail_out = output.size();
            unsigned before = stream.avail_in;
            status = reader_mz_inflate(&stream, MZ_NO_FLUSH);
            produced = output.size() - stream.avail_out;
            if (status != MZ_OK && status != MZ_STREAM_END) {
                ok = false;
                break;
            }
            if (!produced && before == stream.avail_in) {
                ok = false;
                break;
            }
        } else {
            produced = stream.avail_in;
            memcpy(output.data(), stream.next_in, produced);
            stream.avail_in = 0;
        }
        if (produced > cap - total) {
            ok = false;
            break;
        }
        total += produced;
        checksum = crc(output.data(), produced, checksum);
        if (fwrite(output.data(), 1, produced, out) != produced) {
            ok = false;
            break;
        }
        if (inflate && status == MZ_STREAM_END) {
            if (remaining || stream.avail_in)
                ok = false;
            break;
        }
    }
    if (inflate)
        reader_mz_inflateEnd(&stream);
    if (total != expanded || checksum != expected || (inflate && status != MZ_STREAM_END))
        ok = false;
    if (fflush(out) || ferror(out))
        ok = false;
    if (fclose(out))
        ok = false;
    if (!ok) {
        remove(dest.c_str());
        error = "Corrupt, truncated or unwritable EPUB resource";
    }
    return ok;
}
} // namespace reader
