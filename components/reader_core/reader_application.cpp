#include "reader_application.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
namespace reader {
struct DirectoryCloser {
    void operator()(DIR *directory) const { closedir(directory); }
};
static constexpr uint32_t LastBook = 0x52454144;
static const unsigned sizes[] = {18, 22, 24, 28, 32, 36, 40};
static unsigned count_for(View v, size_t books, size_t chapters) {
    return v == View::Library    ? (unsigned)books
           : v == View::Chapters ? (unsigned)chapters
           : v == View::Sizes    ? 7
           : v == View::Menu     ? 4
                                 : 0;
}
Application::Application(const std::string &root)
    : root_(root), font_(root + "/fonts"), journal_(root + "/reader/state") {
    make_dirs(root_ + "/reader/cache");
    make_dirs(root_ + "/reader/state");
    scan();
    // Font files affect pagination; read their identity incrementally, not into RAM.
    layout_key_ = crc("layout-v2", 9);
    const char *faces[] = {"Bookerly.ttf", "Bookerly Bold.ttf", "Bookerly Italic.ttf",
                           "Bookerly Bold Italic.ttf"};
    for (auto name : faces) {
        FILE *f = fopen((root_ + "/fonts/" + name).c_str(), "rb");
        if (f) {
            std::array<uint8_t, 512> b;
            size_t n;
            unsigned total = 0;
            while ((n = fread(b.data(), 1, b.size(), f)) && total <= 2 * 1024 * 1024) {
                layout_key_ = crc(b.data(), n, layout_key_);
                total += n;
                cooperate();
            }
            fclose(f);
        }
    }
    Progress last;
    if (journal_.load(LastBook, last))
        for (unsigned i = 0; i < library_.size(); i++)
            if (crc(library_[i].path.data(), library_[i].path.size()) == last.anchor.offset) {
                open_book(i);
                break;
            }
    visible_ = state_;
}
bool Application::scan() {
    library_.clear();
    message_.clear();
    bool limited = false;
    std::function<void(const std::string &, unsigned)> visit = [&](const std::string &path,
                                                                   unsigned depth) {
        DIR *dir = opendir(path.c_str());
        if (!dir)
            return;
        std::unique_ptr<DIR, DirectoryCloser> directory(dir);
        struct dirent *e;
        while ((e = readdir(dir))) {
            if (e->d_name[0] == '.')
                continue;
            auto full = path + "/" + e->d_name;
            if (full.size() > 255) {
                limited = true;
                continue;
            }
            struct stat st;
            if (stat(full.c_str(), &st))
                continue;
            if (S_ISDIR(st.st_mode)) {
                if (depth < 4)
                    visit(full, depth + 1);
                else
                    limited = true;
            } else {
                std::string name = e->d_name,
                            ext = name.size() > 5 ? name.substr(name.size() - 5) : "";
                for (char &c : ext)
                    c = (char)tolower((unsigned char)c);
                if (ext == ".epub") {
                    if (library_.size() >= 128) {
                        limited = true;
                        break;
                    }
                    library_.push_back({full, name.substr(0, name.size() - 5)});
                }
            }
        }
    };
    visit(root_ + "/books", 0);
    std::sort(library_.begin(), library_.end(),
              [](const LibraryEntry &a, const LibraryEntry &b) { return a.title < b.title; });
    state_.selected = 0;
    if (limited)
        message_ = "Library limit: 128 books, depth 4";
    return true;
}
bool Application::open_book(unsigned index) {
    if (index >= library_.size())
        return false;
    current_index_ = index;
    state_.selected = index;
    message_.clear();
    font_.release();
    if (state_.view == View::Error && storage_retry_) {
        book_.close();
        if (!storage_retry_(storage_context_)) {
            message_ = "SD unavailable; hold right to retry";
            return true;
        }
    }
    if (!book_.open(library_[index].path, root_ + "/reader/cache")) {
        message_ = book_.error;
        state_.view = View::Error;
        return true;
    }
    state_.view = View::Reading;
    state_.anchor = {0, 0};
    state_.size = 24;
    state_.limited = false;
    Progress p;
    if (journal_.load(book_.identity, p) && p.anchor.spine < book_.spine.size()) {
        state_.anchor = p.anchor;
        state_.size = p.font;
    }
    return true;
}
std::string Application::history_path() const {
    char n[80];
    snprintf(n, sizeof n, "/%08lx-%08lx-%u.pages", (unsigned long)book_.identity,
             (unsigned long)layout_key_, state_.size);
    return root_ + "/reader/cache" + n;
}
bool Application::history_previous(Anchor current, Anchor &previous) {
    FILE *f = fopen(history_path().c_str(), "rb");
    if (!f)
        return false;
    fseek(f, 0, SEEK_END);
    long length = ftell(f);
    bool found = false;
    if (length >= 0 && length <= 8192 * 20 && length % 20 == 0)
        for (long pos = length - 20; pos >= 0; pos -= 20) {
            uint32_t r[5];
            fseek(f, pos, SEEK_SET);
            if (fread(r, 1, 20, f) != 20)
                break;
            if (r[4] == crc(r, 16) && r[2] == current.spine && r[3] == current.offset) {
                previous = {r[0], r[1]};
                found = true;
                break;
            }
        }
    fclose(f);
    return found;
}
void Application::history_append(Anchor from, Anchor to) {
    auto path = history_path();
    FILE *f = fopen(path.c_str(), "ab");
    if (!f)
        return;
    fseek(f, 0, SEEK_END);
    long at = ftell(f);
    if (at < 0 || at >= 8192 * 20 || at % 20 != 0) {
        fclose(f);
        f = fopen(path.c_str(), "wb");
        if (!f)
            return;
    }
    uint32_t r[5] = {from.spine, from.offset, to.spine, to.offset, 0};
    r[4] = crc(r, 16);
    fwrite(r, 1, 20, f);
    fclose(f);
}
bool Application::save() {
    if (book_.spine.empty())
        return true;
    Progress p{book_.identity, 0, state_.anchor, state_.size};
    bool ok = journal_.save(p);
    if (ok) {
        Progress last{
            LastBook,
            0,
            {0, crc(library_[current_index_].path.data(), library_[current_index_].path.size())},
            state_.size};
        ok = journal_.save(last);
    }
    return ok;
}
bool Application::event(reader_event_t e) {
    if (e == READER_EVENT_NONE)
        return false;
    if (awaiting_ || draw_pending_) {
        if (e == READER_EVENT_SLEEP || e == READER_EVENT_WAKE) {
            power_pending_ = e == READER_EVENT_SLEEP ? 1 : 0;
            pending_ = READER_EVENT_NONE;
        } else if (power_pending_ != 1)
            pending_ = e;
        return false;
    }
    bool changed = apply_event(e);
    if (changed)
        draw_pending_ = true;
    return changed;
}
bool Application::apply_event(reader_event_t e) {
    if (e == READER_EVENT_SLEEP) {
        if (state_.view != View::Library && state_.view != View::Error && !book_.spine.empty())
            save_warning_ = !save();
        sleeping_ = true;
        pending_ = READER_EVENT_NONE;
        return false;
    }
    if (e == READER_EVENT_WAKE) {
        sleeping_ = false;
        return false;
    }
    if (sleeping_)
        return false;
    direction_ = 0;
    if (state_.view == View::Reading) {
        if (e == READER_EVENT_RIGHT) {
            if (page_.eof)
                return false;
            state_.anchor = page_.next;
            state_.limited = false;
            direction_ = 1;
            return true;
        }
        if (e == READER_EVENT_LEFT) {
            Anchor previous;
            if (state_.anchor.spine == 0 && state_.anchor.offset <= 12)
                return false;
            bool cached = history_previous(state_.anchor, previous);
            Layout l(book_, font_);
            if (!cached && !l.previous(state_.anchor, state_.size, previous)) {
                message_ = book_.error;
                state_.view = View::Error;
                return true;
            }
            state_.limited = !cached;
            state_.stop = state_.anchor;
            state_.anchor = previous;
            direction_ = -1;
            return true;
        }
        if (e == READER_EVENT_HOLD_LEFT) {
            state_.view = View::Menu;
            state_.selected = 0;
            return true;
        }
        if (e == READER_EVENT_HOLD_RIGHT) {
            state_.view = View::Chapters;
            state_.selected = state_.anchor.spine;
            return true;
        }
        return false;
    }
    if (state_.view == View::Error) {
        if (e == READER_EVENT_HOLD_LEFT) {
            scan();
            state_.view = View::Library;
            return true;
        }
        if (e == READER_EVENT_HOLD_RIGHT)
            return open_book(current_index_);
        return false;
    }
    if (e == READER_EVENT_LEFT || e == READER_EVENT_RIGHT) {
        unsigned count = count_for(state_.view, library_.size(), book_.spine.size());
        if (!count)
            return false;
        unsigned old = state_.selected;
        if (e == READER_EVENT_LEFT && state_.selected)
            state_.selected--;
        if (e == READER_EVENT_RIGHT && state_.selected + 1 < count)
            state_.selected++;
        return state_.selected != old;
    }
    if (e == READER_EVENT_HOLD_LEFT) {
        if (state_.view == View::Library) {
            scan();
            return true;
        }
        state_.view = View::Reading;
        return true;
    }
    if (e == READER_EVENT_HOLD_RIGHT) {
        if (state_.view == View::Library) {
            if (library_.empty()) {
                scan();
                return true;
            }
            return open_book(state_.selected);
        }
        if (state_.view == View::Chapters) {
            state_.anchor = {state_.selected, 0};
            state_.limited = false;
            state_.view = View::Reading;
            return true;
        }
        if (state_.view == View::Sizes) {
            state_.size = sizes[state_.selected];
            state_.limited = false;
            state_.view = View::Reading;
            return true;
        }
        if (state_.view == View::Menu) {
            unsigned select = state_.selected;
            state_.selected = 0;
            if (select == 0)
                state_.view = View::Reading;
            else if (select == 1) {
                bool saved = save();
                scan();
                if (!saved)
                    message_ = "Reading position could not be saved";
                state_.view = View::Library;
            } else if (select == 2) {
                state_.view = View::Chapters;
                state_.selected = state_.anchor.spine;
            } else {
                state_.view = View::Sizes;
                for (unsigned i = 0; i < 7; i++)
                    if (sizes[i] == state_.size)
                        state_.selected = i;
            }
            return true;
        }
    }
    return false;
}
bool Application::render(uint8_t *frame) {
    if (!frame || awaiting_ || sleeping_)
        return false;
    reader_framebuffer_clear(frame, false);
    if (state_.view == View::Reading) {
        Layout l(book_, font_);
        if (!l.render(state_.anchor, state_.size, frame, page_,
                      state_.limited ? &state_.stop : nullptr)) {
            message_ = book_.error;
            state_.view = View::Error;
            reader_framebuffer_clear(frame, false);
        } else {
            state_.anchor = page_.start;
            font_.text(frame, 24, 8, book_.title, 16);
            font_.text(frame, 24, 923,
                       "Chapter " + std::to_string(state_.anchor.spine + 1) +
                           (save_warning_ ? "  SAVE FAILED" : ""),
                       16);
        }
    }
    if (state_.view != View::Reading) {
        std::string heading = state_.view == View::Library    ? "Library"
                              : state_.view == View::Menu     ? "Reading menu"
                              : state_.view == View::Chapters ? "Chapters"
                              : state_.view == View::Sizes    ? "Font size"
                                                              : "Cannot open book";
        font_.text(frame, 24, 16, heading, 28, 1);
        if (state_.view == View::Error) {
            font_.text(frame, 24, 100, message_, 18);
            font_.text(frame, 24, 180, "Hold left: library. Hold right: retry.", 16);
        } else {
            unsigned count = count_for(state_.view, library_.size(), book_.spine.size()),
                     start = state_.selected / 14 * 14;
            static const char *menu[] = {"Return to reading", "Library", "Chapters", "Font size"};
            for (unsigned i = start; i < count && i < start + 14; i++) {
                std::string label = state_.view == View::Library    ? library_[i].title
                                    : state_.view == View::Chapters ? book_.chapter_titles[i]
                                    : state_.view == View::Sizes    ? std::to_string(sizes[i])
                                                                    : menu[i];
                font_.text(frame, 24, 80 + (i - start) * 52,
                           (i == state_.selected ? "> " : "  ") + label, 22,
                           i == state_.selected ? 1 : 0);
            }
            if (state_.view == View::Library && library_.empty())
                font_.text(frame, 24, 120, "Copy EPUB files into /books, then hold right.", 18);
            font_.text(frame, 24, 860, "Tap: move. Hold right: select.", 16);
            font_.text(frame, 24, 890, "Hold left: back. Both: sleep.", 16);
            if (!font_.available())
                font_.text(frame, 24, 920, "Bookerly missing: using fallback font", 16);
            else if (!message_.empty())
                font_.text(frame, 24, 920, message_, 16);
        }
    }
    awaiting_ = true;
    draw_pending_ = false;
    return true;
}
bool Application::displayed(bool success) {
    if (!awaiting_)
        return false;
    awaiting_ = false;
    bool redraw = false;
    if (success) {
        if (state_.view == View::Reading) {
            if (direction_ == 1 && visible_book_ == book_.identity)
                history_append(visible_.anchor, state_.anchor);
            bool warning = !save();
            redraw = warning != save_warning_;
            save_warning_ = warning;
        }
        visible_ = state_;
        visible_page_ = page_;
        visible_book_ = book_.identity;
    } else {
        state_ = visible_;
        page_ = visible_page_;
        message_ = "Display failed; next action retries";
    }
    direction_ = 0;
    if (power_pending_ >= 0) {
        sleeping_ = power_pending_ != 0;
        if (sleeping_ && state_.view != View::Library && state_.view != View::Error &&
            !book_.spine.empty())
            save_warning_ = !save();
        power_pending_ = -1;
        if (sleeping_)
            pending_ = READER_EVENT_NONE;
    }
    if (pending_ != READER_EVENT_NONE && !sleeping_) {
        auto e = pending_;
        pending_ = READER_EVENT_NONE;
        redraw = event(e) || redraw;
    }
    if (redraw && !sleeping_)
        draw_pending_ = true;
    return redraw && !sleeping_;
}
} // namespace reader
