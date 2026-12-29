#pragma once
#include "reader_gesture.h"
#include "reader_render.hpp"
namespace reader {
enum class View { Library, Reading, Menu, Chapters, Sizes, Error };
struct LibraryEntry {
    std::string path, title;
};
class Application {
    struct State {
        View view = View::Library;
        unsigned selected = 0, size = 24;
        Anchor anchor{};
        bool limited = false;
        Anchor stop{};
    } state_, visible_;
    std::string root_, message_;
    Font font_;
    Journal journal_;
    Book book_;
    std::vector<LibraryEntry> library_;
    Page page_{}, visible_page_{};
    bool awaiting_ = false, sleeping_ = false, save_warning_ = false, draw_pending_ = true;
    reader_event_t pending_ = READER_EVENT_NONE;
    int power_pending_ = -1, direction_ = 0;
    bool (*storage_retry_)(void *) = nullptr;
    void *storage_context_ = nullptr;
    uint32_t visible_book_ = 0, layout_key_ = 0;
    unsigned current_index_ = 0;
    bool apply_event(reader_event_t event);
    bool open_book(unsigned index);
    bool scan();
    bool save();
    std::string history_path() const;
    bool history_previous(Anchor current, Anchor &previous);
    void history_append(Anchor from, Anchor to);

  public:
    explicit Application(const std::string &root);
    void set_storage_retry(bool (*callback)(void *), void *context) {
        storage_retry_ = callback;
        storage_context_ = context;
    }
    bool event(reader_event_t event);
    bool render(uint8_t *frame);
    // Acknowledge exactly one render; only successful acknowledgements persist position.
    bool displayed(bool success);
    bool sleeping() const {
        return sleeping_;
    }
    bool awaiting() const {
        return awaiting_;
    }
    View view() const {
        return state_.view;
    }
    Anchor position() const {
        return state_.anchor;
    }
    unsigned font_size() const {
        return state_.size;
    }
    const Page &page() const {
        return page_;
    }
    size_t library_size() const {
        return library_.size();
    }
    const std::string &message() const {
        return message_;
    }
    size_t font_peak() const {
        return font_.peak_bytes();
    }
};
} // namespace reader
