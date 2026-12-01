// SPDX-License-Identifier: MIT

#include "model.hpp"

#include <algorithm>
#include <cctype>

namespace notes {
namespace {

bool is_continuation(unsigned char byte) { return (byte & 0xC0U) == 0x80U; }

// Moves `pos` back to the start of a UTF-8 sequence.
std::size_t align_down(std::string_view text, std::size_t pos) {
    while (pos > 0 && pos < text.size() && is_continuation(static_cast<unsigned char>(text[pos]))) {
        --pos;
    }
    return pos;
}

std::size_t align_up(std::string_view text, std::size_t pos) {
    while (pos < text.size() && is_continuation(static_cast<unsigned char>(text[pos]))) {
        ++pos;
    }
    return pos;
}

std::string trim(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

bool has_tag(const Entry& entry, const std::string& tag) {
    const std::vector<std::string> tags = split_tags(entry.tags);
    return std::find(tags.begin(), tags.end(), tag) != tags.end();
}

} // namespace

std::string_view sort_name(Sort sort) noexcept {
    switch (sort) {
    case Sort::Created:
        return "created";
    case Sort::Title:
        return "title";
    case Sort::Updated:
        break;
    }
    return "updated";
}

Sort parse_sort(std::string_view name) noexcept {
    if (name == "created") {
        return Sort::Created;
    }
    return name == "title" ? Sort::Title : Sort::Updated;
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

int count_words(std::string_view text) {
    int words = 0;
    bool inside = false;
    for (const char c : text) {
        const bool space = std::isspace(static_cast<unsigned char>(c)) != 0;
        if (!space && !inside) {
            ++words;
        }
        inside = !space;
    }
    return words;
}

std::vector<std::string> split_tags(std::string_view text) {
    std::vector<std::string> tags;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        std::size_t end = text.find(',', begin);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string tag = lower(trim(text.substr(begin, end - begin)));
        if (!tag.empty() && std::find(tags.begin(), tags.end(), tag) == tags.end()) {
            tags.push_back(std::move(tag));
        }
        begin = end + 1;
    }
    return tags;
}

std::string normalize_tags(std::string_view text) {
    std::string joined;
    for (const std::string& tag : split_tags(text)) {
        joined += (joined.empty() ? "" : ",") + tag;
    }
    return joined;
}

std::string snippet(std::string_view body, std::size_t limit) {
    std::string out;
    std::size_t pos = 0;
    while (pos < body.size() && out.empty()) {
        std::size_t end = body.find('\n', pos);
        if (end == std::string_view::npos) {
            end = body.size();
        }
        bool pending_space = false;
        for (std::size_t i = pos; i < end; ++i) {
            const char c = body[i];
            if (std::isspace(static_cast<unsigned char>(c)) != 0) {
                pending_space = !out.empty();
                continue;
            }
            if (pending_space) {
                out += ' ';
                pending_space = false;
            }
            out += c;
        }
        pos = end + 1;
    }
    if (out.size() > limit) {
        out.resize(align_down(out, limit));
        out += "...";
    }
    return out;
}

Match find_match(std::string_view text, std::string_view query, std::size_t context) {
    Match match;
    if (query.empty()) {
        return match;
    }
    const std::string haystack = lower(std::string(text));
    const std::string needle = lower(std::string(query));
    const std::size_t at = haystack.find(needle);
    if (at == std::string::npos) {
        return match;
    }
    match.found = true;
    const std::size_t from = align_up(text, at > context ? at - context : 0);
    const std::size_t to = align_down(text, std::min(text.size(), at + needle.size() + context));
    match.pre = (from > 0 ? "..." : "") + std::string(text.substr(from, at - from));
    match.hit = std::string(text.substr(at, needle.size()));
    match.post = std::string(text.substr(at + needle.size(), to - (at + needle.size()))) +
                 (to < text.size() ? "..." : "");
    return match;
}

const Notebook* find_notebook(const Library& library, int id) noexcept {
    const auto found = std::find_if(library.notebooks.begin(), library.notebooks.end(),
                                    [id](const Notebook& nb) { return nb.id == id; });
    return found == library.notebooks.end() ? nullptr : &*found;
}

Entry* find_entry(Library& library, int id) noexcept {
    const auto found = std::find_if(library.entries.begin(), library.entries.end(),
                                    [id](const Entry& entry) { return entry.id == id; });
    return found == library.entries.end() ? nullptr : &*found;
}

const Entry* find_entry(const Library& library, int id) noexcept {
    const auto found = std::find_if(library.entries.begin(), library.entries.end(),
                                    [id](const Entry& entry) { return entry.id == id; });
    return found == library.entries.end() ? nullptr : &*found;
}

std::vector<int> notebook_subtree(const Library& library, int id) {
    std::vector<int> ids{id};
    for (std::size_t i = 0; i < ids.size(); ++i) {
        for (const Notebook& nb : library.notebooks) {
            if (nb.parent == ids[i] && std::find(ids.begin(), ids.end(), nb.id) == ids.end()) {
                ids.push_back(nb.id);
            }
        }
    }
    return ids;
}

std::string notebook_path(const Library& library, int id) {
    std::string path;
    for (int hops = 0; hops < 16; ++hops) {
        const Notebook* nb = find_notebook(library, id);
        if (nb == nullptr) {
            break;
        }
        path = nb->name + (path.empty() ? "" : " / ") + path;
        id = nb->parent;
    }
    return path;
}

int depth_of(const Library& library, int id) noexcept {
    int depth = 0;
    for (const Notebook* nb = find_notebook(library, id);
         nb != nullptr && nb->parent != 0 && depth < 16; nb = find_notebook(library, nb->parent)) {
        ++depth;
    }
    return depth;
}

int next_entry_id(const Library& library) noexcept {
    int next = 1;
    for (const Entry& entry : library.entries) {
        next = std::max(next, entry.id + 1);
    }
    return next;
}

int next_notebook_id(const Library& library) noexcept {
    int next = kInbox + 1;
    for (const Notebook& nb : library.notebooks) {
        next = std::max(next, nb.id + 1);
    }
    return next;
}

std::vector<int> select_entries(const Library& library, const Filter& filter) {
    std::vector<int> scope;
    if (filter.notebook != kAllNotes) {
        scope = notebook_subtree(library, filter.notebook);
    }
    std::vector<const Entry*> picked;
    for (const Entry& entry : library.entries) {
        if (entry.trashed != filter.trashed) {
            continue;
        }
        if (!scope.empty() &&
            std::find(scope.begin(), scope.end(), entry.notebook) == scope.end()) {
            continue;
        }
        if (!filter.tag.empty() && !has_tag(entry, filter.tag)) {
            continue;
        }
        if (filter.pinned_only && !entry.pinned) {
            continue;
        }
        picked.push_back(&entry);
    }
    std::stable_sort(picked.begin(), picked.end(), [&filter](const Entry* a, const Entry* b) {
        if (a->pinned != b->pinned) {
            return a->pinned;
        }
        switch (filter.sort) {
        case Sort::Created:
            return a->created != b->created ? a->created > b->created : a->id > b->id;
        case Sort::Title: {
            const std::string x = lower(a->title);
            const std::string y = lower(b->title);
            return x != y ? x < y : a->id < b->id;
        }
        case Sort::Updated:
            break;
        }
        return a->updated != b->updated ? a->updated > b->updated : a->id > b->id;
    });
    std::vector<int> ids;
    ids.reserve(picked.size());
    for (const Entry* entry : picked) {
        ids.push_back(entry->id);
    }
    return ids;
}

std::vector<int> search_entries(const Library& library, std::string_view query) {
    std::vector<int> title_hits;
    std::vector<int> other_hits;
    const std::string needle = lower(std::string(query));
    if (needle.empty()) {
        return {};
    }
    for (const Entry& entry : library.entries) {
        if (entry.trashed) {
            continue;
        }
        if (lower(entry.title).find(needle) != std::string::npos) {
            title_hits.push_back(entry.id);
        } else if (lower(entry.body).find(needle) != std::string::npos ||
                   entry.tags.find(needle) != std::string::npos) {
            other_hits.push_back(entry.id);
        }
    }
    const auto newest_first = [&library](int a, int b) {
        return find_entry(library, a)->updated > find_entry(library, b)->updated;
    };
    std::stable_sort(title_hits.begin(), title_hits.end(), newest_first);
    std::stable_sort(other_hits.begin(), other_hits.end(), newest_first);
    title_hits.insert(title_hits.end(), other_hits.begin(), other_hits.end());
    return title_hits;
}

} // namespace notes
