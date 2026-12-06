// SPDX-License-Identifier: MIT

#include "tessera/ui/style/symbol.hpp"

namespace tessera::ui::style {

Symbol SymbolTable::intern(std::string_view name) {
    if (name.empty()) {
        return Symbol::None;
    }
    {
        const std::shared_lock lock(mutex_);
        if (const auto found = index_.find(name); found != index_.end()) {
            return found->second;
        }
    }
    const std::unique_lock lock(mutex_);
    // Another thread may have interned the name between the two locks.
    if (const auto found = index_.find(name); found != index_.end()) {
        return found->second;
    }
    names_.emplace_back(name);
    const auto symbol = static_cast<Symbol>(names_.size());
    index_.emplace(std::string_view(names_.back()), symbol);
    return symbol;
}

Symbol SymbolTable::find(std::string_view name) const {
    const std::shared_lock lock(mutex_);
    const auto found = index_.find(name);
    return found == index_.end() ? Symbol::None : found->second;
}

std::string_view SymbolTable::name(Symbol symbol) const noexcept {
    const std::shared_lock lock(mutex_);
    const auto index = static_cast<std::size_t>(symbol);
    return index == 0 || index > names_.size() ? std::string_view{}
                                               : std::string_view(names_[index - 1]);
}

std::size_t SymbolTable::size() const noexcept {
    const std::shared_lock lock(mutex_);
    return names_.size();
}

SymbolTable& symbols() {
    static SymbolTable* const table = new SymbolTable;
    return *table;
}

} // namespace tessera::ui::style
