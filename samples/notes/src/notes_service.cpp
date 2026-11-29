// SPDX-License-Identifier: MIT

#include "notes_service.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace notes {
namespace {

constexpr const char* kCursor = "\xE2\x80\xBA"; // U+203A, the selection marker

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

} // namespace

NotesService::NotesService(tessera::ui::UpdateScheduler& scheduler,
                           tessera::appfw::RouterService& router, std::function<std::string()> now)
    : router_(&router), now_(std::move(now)), items_(scheduler, {}), current_(scheduler, {}),
      count_(scheduler, 0) {}

bool NotesService::on_list() const {
    const std::string& path = router_->pathname().get();
    return path.empty() || path == "/";
}

bool NotesService::on_editor() const { return router_->pathname().get().rfind("/note/", 0) == 0; }

bool NotesService::matches(const Note& note) const {
    if (query_.empty()) {
        return true;
    }
    const std::string needle = lower(query_);
    return lower(note.title).find(needle) != std::string::npos ||
           lower(note.body).find(needle) != std::string::npos;
}

void NotesService::rebuild() {
    std::vector<Note> rows;
    visible_ids_.clear();
    for (const Note& note : all_) {
        if (matches(note)) {
            rows.push_back(note);
            visible_ids_.push_back(note.id);
        }
    }
    selected_ = rows.empty() ? 0 : std::clamp(selected_, 0, static_cast<int>(rows.size()) - 1);
    if (!rows.empty()) {
        rows[static_cast<std::size_t>(selected_)].marker = kCursor;
    }
    // The row keeps the body out of the list: the list shows title and date only.
    for (Note& row : rows) {
        row.body.clear();
    }
    items_.set(std::move(rows));
    count_.set(static_cast<int>(all_.size()));
}

void NotesService::load(std::vector<Note> notes) {
    all_ = std::move(notes);
    rebuild();
}

void NotesService::search(const std::string& query) {
    query_ = query;
    selected_ = 0;
    rebuild();
}

void NotesService::open(int id) {
    Note draft;
    if (id != 0) {
        const auto found = std::find_if(all_.begin(), all_.end(),
                                        [id](const Note& note) { return note.id == id; });
        if (found == all_.end()) {
            return;
        }
        draft = *found;
        draft.marker.clear();
    }
    current_.set(std::move(draft));
    router_->push("/note/" + std::to_string(id));
}

void NotesService::edit_title(const std::string& text) {
    Note draft = current_.get();
    draft.title = text;
    current_.set(std::move(draft));
}

void NotesService::edit_body(const std::string& text) {
    Note draft = current_.get();
    draft.body = text;
    current_.set(std::move(draft));
}

void NotesService::commit() {
    if (!on_editor()) {
        return;
    }
    Note draft = current_.get();
    if (draft.title.empty()) {
        return;
    }
    draft.updated = now_();
    draft.marker.clear();
    if (draft.id == 0) {
        int next = 1;
        for (const Note& note : all_) {
            next = std::max(next, note.id + 1);
        }
        draft.id = next;
        all_.insert(all_.begin(), draft);
    } else {
        const auto found = std::find_if(all_.begin(), all_.end(),
                                        [&draft](const Note& note) { return note.id == draft.id; });
        if (found == all_.end()) {
            return;
        }
        all_.erase(found);
        all_.insert(all_.begin(), draft);
    }
    selected_ = 0;
    current_.set(std::move(draft));
    rebuild();
    if (on_change_) {
        on_change_();
    }
}

void NotesService::remove_current() {
    const int id = current_.get().id;
    current_.set(Note{});
    if (id == 0) {
        return;
    }
    std::erase_if(all_, [id](const Note& note) { return note.id == id; });
    rebuild();
    if (on_change_) {
        on_change_();
    }
}

void NotesService::move(int delta) {
    if (!on_list() || visible_ids_.empty()) {
        return;
    }
    selected_ = std::clamp(selected_ + delta, 0, static_cast<int>(visible_ids_.size()) - 1);
    rebuild();
}

void NotesService::open_selected() {
    if (!on_list() || visible_ids_.empty()) {
        return;
    }
    open(visible_ids_[static_cast<std::size_t>(selected_)]);
}

} // namespace notes
