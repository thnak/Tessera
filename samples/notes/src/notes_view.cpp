// SPDX-License-Identifier: MIT
//
// What NotesService publishes: the visible rows, the sidebar folders and tags, the markdown preview
// blocks and the info record. Everything here is derived from the library and the view state.

#include "notes_service.hpp"

#include "markdown.hpp"

#include <algorithm>
#include <map>
#include <string_view>
#include <utility>

namespace notes {
namespace {

constexpr const char* kCursor = "\xE2\x80\xBA"; // U+203A, the cursor marker
constexpr std::size_t kContext = 28;
constexpr std::size_t kSnippet = 90;

Row title_row(const Entry& entry) {
    Row row;
    row.id = entry.id;
    row.title = entry.title;
    return row;
}

} // namespace

std::vector<Notebook> NotesService::notebooks_in_order() const {
    std::vector<Notebook> ordered;
    std::vector<const Notebook*> level;
    const auto children_of = [this](int parent) {
        std::vector<const Notebook*> found;
        for (const Notebook& nb : lib_.notebooks) {
            if (nb.parent == parent && nb.id != 0) {
                found.push_back(&nb);
            }
        }
        std::sort(found.begin(), found.end(), [](const Notebook* a, const Notebook* b) {
            return a->id == kInbox ? b->id != kInbox
                                   : (b->id != kInbox && lower(a->name) < lower(b->name));
        });
        return found;
    };
    const auto walk = [&](auto&& self, int parent, int depth) -> void {
        if (depth > 8) {
            return;
        }
        for (const Notebook* nb : children_of(parent)) {
            ordered.push_back(*nb);
            self(self, nb->id, depth + 1);
        }
    };
    walk(walk, 0, 0);
    return ordered;
}

namespace {

// A text node's layout drops the blank at its edge, so the words around a highlight would run
// together; a no-break space survives.
std::string keep_edge_blanks(std::string text, bool leading) {
    constexpr std::string_view kNoBreak = "\xC2\xA0";
    if (!text.empty() && leading && text.front() == ' ') {
        text.replace(0, 1, kNoBreak);
    } else if (!text.empty() && !leading && text.back() == ' ') {
        text.replace(text.size() - 1, 1, kNoBreak);
    }
    return text;
}

} // namespace

Row NotesService::make_row(const Entry& entry, int index) const {
    Row row = title_row(entry);
    row.mark = index == cursor_ ? kCursor : "";
    // Always shown, with a no-break blank (a plain one at the edge of a word is dropped by text
    // layout): a box that only appeared once something was checked moved every row's text.
    row.check = checked_.contains(entry.id) ? "[x]" : "[\xC2\xA0]";
    row.pin = entry.pinned ? "*" : "";
    row.snippet = snippet(entry.body, kSnippet);
    row.tags.clear();
    for (const std::string& tag : split_tags(entry.tags)) {
        row.tags += (row.tags.empty() ? "#" : " #") + tag;
    }
    row.updated = entry.updated;
    if (view_ == View::Search) {
        const Match in_title = find_match(entry.title, query_, kContext);
        const Match in_body = find_match(entry.body, query_, kContext);
        if (in_title.found) {
            row.tpre = keep_edge_blanks(in_title.pre, false);
            row.thit = in_title.hit;
            row.tpost = keep_edge_blanks(in_title.post, true);
            row.title.clear();
        }
        if (in_body.found) {
            row.pre = keep_edge_blanks(in_body.pre, false);
            row.hit = in_body.hit;
            row.post = keep_edge_blanks(in_body.post, true);
            row.snippet.clear();
        }
    }
    return row;
}

void NotesService::build_rows() {
    switch (view_) {
    case View::Trash:
        ids_ = select_entries(lib_, filter_);
        break;
    case View::Search:
        ids_ = search_entries(lib_, query_);
        break;
    case View::Notebook:
    case View::Settings:
        filter_.trashed = false;
        ids_ = select_entries(lib_, filter_);
        break;
    }
    hidden_ = ids_.size() > kMaxRows ? static_cast<int>(ids_.size() - kMaxRows) : 0;
    if (hidden_ > 0) {
        ids_.resize(kMaxRows);
    }
    cursor_ = ids_.empty() ? 0 : std::clamp(cursor_, 0, static_cast<int>(ids_.size()) - 1);
    std::erase_if(checked_,
                  [this](int id) { return std::find(ids_.begin(), ids_.end(), id) == ids_.end(); });
    std::vector<Row> rows;
    rows.reserve(ids_.size());
    for (std::size_t i = 0; i < ids_.size(); ++i) {
        rows.push_back(make_row(*find_entry(lib_, ids_[i]), static_cast<int>(i)));
    }
    rows_.set(std::move(rows));
}

void NotesService::build_sidebar() {
    folder_order_ = notebooks_in_order();
    std::vector<Folder> folders;
    for (const Notebook& nb : folder_order_) {
        Folder folder;
        folder.id = nb.id;
        folder.name = nb.name;
        folder.depth = depth_of(lib_, nb.id);
        folder.active = view_ == View::Notebook && filter_.notebook == nb.id;
        Filter all;
        all.notebook = nb.id;
        folder.count = static_cast<int>(select_entries(lib_, all).size());
        folders.push_back(std::move(folder));
    }
    folders_.set(std::move(folders));

    std::map<std::string, int> counts;
    for (const Entry& entry : lib_.entries) {
        if (!entry.trashed) {
            for (const std::string& tag : split_tags(entry.tags)) {
                ++counts[tag];
            }
        }
    }
    std::vector<std::pair<std::string, int>> ordered(counts.begin(), counts.end());
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const auto& a, const auto& b) { return a.second > b.second; });
    std::vector<TagItem> tags;
    for (const auto& [name, count] : ordered) {
        TagItem item;
        item.name = name;
        item.count = count;
        item.active = name == filter_.tag;
        tags.push_back(std::move(item));
    }
    tags_.set(std::move(tags));
}

// The preview shows the open draft; in the trash it shows the cursor row, read only.
void NotesService::build_preview() {
    std::string body;
    Note shown = draft_;
    if (view_ == View::Trash) {
        shown = Note{};
        if (!ids_.empty()) {
            const Entry& entry = *find_entry(lib_, ids_[static_cast<std::size_t>(cursor_)]);
            shown.id = entry.id;
            shown.title = entry.title;
            shown.body = entry.body;
            shown.notebook = entry.notebook;
            shown.tags = entry.tags;
            shown.pinned = entry.pinned;
            shown.created = entry.created;
            shown.updated = entry.updated;
        }
    }
    shown.words = count_words(shown.body);
    shown.chars = static_cast<int>(shown.body.size());
    shown.place = notebook_path(lib_, shown.notebook);
    current_.set(shown);
    std::vector<Block> blocks;
    for (const Run& run : parse_markdown(shown.body)) {
        Block block;
        block.kind = run.kind;
        block.text = keep_edge_blanks(keep_edge_blanks(run.text, true), false);
        blocks.push_back(std::move(block));
    }
    blocks_.set(std::move(blocks));
}

Info NotesService::make_info() const {
    Info info;
    switch (view_) {
    case View::Trash:
        info.view = "trash";
        break;
    case View::Search:
        info.view = "search";
        break;
    case View::Settings:
        info.view = "settings";
        break;
    case View::Notebook:
        info.view = "notebook";
        break;
    }
    if (view_ == View::Notebook && filter_.notebook != kAllNotes) {
        info.heading = notebook_path(lib_, filter_.notebook);
    }
    info.shown = static_cast<int>(ids_.size());
    info.more = hidden_;
    for (const Entry& entry : lib_.entries) {
        (entry.trashed ? info.trash : info.total) += 1;
    }
    info.checked = static_cast<int>(checked_.size());
    info.notebook = filter_.notebook;
    info.default_notebook = default_notebook_;
    info.sort = std::string(sort_name(filter_.sort));
    info.pinned_only = filter_.pinned_only;
    info.tag = filter_.tag;
    info.tag_count = static_cast<int>(tags_.get().size());
    info.query = query_;
    info.new_name = new_notebook_;
    info.editing = editing();
    info.dirty = dirty();
    info.can_undo = history_.can_undo();
    info.can_redo = history_.can_redo();
    info.can_untrash = !last_trashed_.empty();
    info.confirm = confirm_;
    info.status = status_;
    info.status_n = status_n_;
    info.save = info.dirty ? "dirty" : save_phase_;
    info.menu = menu_;
    info.cursor = ids_.empty() ? -1 : cursor_;
    info.can_delete_notebook = view_ == View::Notebook && filter_.notebook > kInbox;
    info.first_run = lib_.entries.empty();
    return info;
}

void NotesService::publish_info() {
    const Info info = make_info();
    shown_.set(info.shown);
    total_.set(info.total);
    checked_count_.set(info.checked);
    trash_.set(info.trash);
    status_n_obs_.set(info.status_n);
    more_.set(info.more);
    words_.set(current_.get().words);
    chars_.set(current_.get().chars);
    info_.set(info);
}

} // namespace notes
