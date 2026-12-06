// SPDX-License-Identifier: MIT

#include "tessera/ui/style/symbol.hpp"

namespace tessera::ui::style {

Symbol SymbolTable::intern(std::string_view name) {
    if (name.empty()) {
        return Symbol::None;
    }
    if (const auto found = index_.find(name); found != index_.end()) {
        return found->second;
    }
    names_.emplace_back(name);
    const auto symbol = static_cast<Symbol>(names_.size());
    index_.emplace(std::string_view(names_.back()), symbol);
    return symbol;
}

Symbol SymbolTable::find(std::string_view name) const {
    const auto found = index_.find(name);
    return found == index_.end() ? Symbol::None : found->second;
}

std::string_view SymbolTable::name(Symbol symbol) const noexcept {
    const auto index = static_cast<std::size_t>(symbol);
    return index == 0 || index > names_.size() ? std::string_view{}
                                               : std::string_view(names_[index - 1]);
}

} // namespace tessera::ui::style
