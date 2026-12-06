// SPDX-License-Identifier: MIT

#include "tessera/ui/style/class_list.hpp"

#include <cctype>

namespace tessera::ui::style {
namespace {

bool is_space(char c) {
    return std::isspace(static_cast<unsigned char>(c)) != 0;
}

bool blank(std::string_view text) {
    for (const char c : text) {
        if (!is_space(c)) {
            return false;
        }
    }
    return true;
}

} // namespace

ClassList ClassListTable::intern(std::string_view text) {
    if (blank(text)) {
        return ClassList::None;
    }
    {
        const std::shared_lock lock(mutex_);
        if (const auto found = index_.find(text); found != index_.end()) {
            return found->second;
        }
    }
    // Tokenize outside the exclusive lock: interning the names takes the symbol table's own lock.
    std::vector<Symbol> tokens;
    for (std::size_t i = 0; i < text.size();) {
        while (i < text.size() && is_space(text[i])) {
            ++i;
        }
        const std::size_t begin = i;
        while (i < text.size() && !is_space(text[i])) {
            ++i;
        }
        if (i > begin) {
            tokens.push_back(symbols().intern(text.substr(begin, i - begin)));
        }
    }
    const std::unique_lock lock(mutex_);
    if (const auto found = index_.find(text); found != index_.end()) {
        return found->second;
    }
    Entry& entry = entries_.emplace_back(Entry{std::string(text), std::move(tokens)});
    const auto list = static_cast<ClassList>(entries_.size());
    index_.emplace(std::string_view(entry.text), list);
    return list;
}

std::span<const Symbol> ClassListTable::symbols_of(ClassList list) const noexcept {
    const std::shared_lock lock(mutex_);
    const auto index = static_cast<std::size_t>(list);
    if (index == 0 || index > entries_.size()) {
        return {};
    }
    return entries_[index - 1].tokens;
}

std::string_view ClassListTable::text(ClassList list) const noexcept {
    const std::shared_lock lock(mutex_);
    const auto index = static_cast<std::size_t>(list);
    if (index == 0 || index > entries_.size()) {
        return {};
    }
    return entries_[index - 1].text;
}

std::size_t ClassListTable::size() const noexcept {
    const std::shared_lock lock(mutex_);
    return entries_.size();
}

ClassListTable& class_lists() {
    static ClassListTable* const table = new ClassListTable;
    return *table;
}

} // namespace tessera::ui::style
