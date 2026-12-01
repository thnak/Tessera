// SPDX-License-Identifier: MIT
//
// The notes library as plain data: notebooks, entries (live or in the trash) and the pure helpers
// the service builds its views from (tags, word counts, snippets, search matches, sort order).
// Nothing here knows about the UI, a clock or a file, so the tests call it directly.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace notes {

// The id of "All notes": a view over every notebook, never a stored notebook.
inline constexpr int kAllNotes = 0;
// The notebook a first launch starts with and where notes of a deleted notebook go.
inline constexpr int kInbox = 1;

struct Notebook {
    int id = 0;
    std::string name;
    int parent = 0; // 0: top level

    [[nodiscard]] bool operator==(const Notebook&) const = default;
};

struct Entry {
    int id = 0;
    std::string title;
    std::string body;
    int notebook = kInbox;
    std::string tags; // normalized: lower case, unique, "a,b"
    bool pinned = false;
    bool trashed = false;
    std::string created;
    std::string updated;

    [[nodiscard]] bool operator==(const Entry&) const = default;
};

struct Library {
    std::vector<Notebook> notebooks{Notebook{kInbox, "Inbox", 0}};
    std::vector<Entry> entries;

    [[nodiscard]] bool operator==(const Library&) const = default;
};

// Ordering of the visible rows. Pinned entries always come first.
enum class Sort { Updated, Created, Title };

[[nodiscard]] std::string_view sort_name(Sort sort) noexcept;
[[nodiscard]] Sort parse_sort(std::string_view name) noexcept;

// --- text helpers (ASCII case folding; UTF-8 bytes above 0x7F are left alone) -----------------

[[nodiscard]] std::string lower(std::string text);
[[nodiscard]] int count_words(std::string_view text);
// "Work, work,Ideas" -> {"work", "ideas"}: trimmed, folded, unique, in first-seen order.
[[nodiscard]] std::vector<std::string> split_tags(std::string_view text);
[[nodiscard]] std::string normalize_tags(std::string_view text);
// The first non-empty line of `body`, whitespace collapsed, cut to `limit` bytes on a UTF-8
// boundary.
[[nodiscard]] std::string snippet(std::string_view body, std::size_t limit);

// A case-insensitive match of `query` in `text`, with up to `context` bytes around it (cut on UTF-8
// boundaries, "..." where text was dropped). found is false (and everything else empty) without
// one.
struct Match {
    bool found = false;
    std::string pre;
    std::string hit;
    std::string post;
};
[[nodiscard]] Match find_match(std::string_view text, std::string_view query, std::size_t context);

// --- library queries ---------------------------------------------------------------------------

[[nodiscard]] const Notebook* find_notebook(const Library& library, int id) noexcept;
[[nodiscard]] Entry* find_entry(Library& library, int id) noexcept;
[[nodiscard]] const Entry* find_entry(const Library& library, int id) noexcept;
// `id` itself and every notebook below it.
[[nodiscard]] std::vector<int> notebook_subtree(const Library& library, int id);
// "Work / Plans" for a nested notebook; "" for an unknown id.
[[nodiscard]] std::string notebook_path(const Library& library, int id);
[[nodiscard]] int depth_of(const Library& library, int id) noexcept;
[[nodiscard]] int next_entry_id(const Library& library) noexcept;
[[nodiscard]] int next_notebook_id(const Library& library) noexcept;

struct Filter {
    int notebook = kAllNotes; // kAllNotes: every notebook
    std::string tag;          // empty: any
    bool pinned_only = false;
    bool trashed = false; // the trash view
    Sort sort = Sort::Updated;
};

// The ids of the entries a view shows, in order.
[[nodiscard]] std::vector<int> select_entries(const Library& library, const Filter& filter);
// Live entries containing `query` in the title, body or a tag, best (title) matches first.
[[nodiscard]] std::vector<int> search_entries(const Library& library, std::string_view query);

} // namespace notes
