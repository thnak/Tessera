// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/static_names.hpp"
#include "tessera/foundation/value/string_op_counters.hpp"
#include "tessera/foundation/value/symbol.hpp"

namespace tessera::ui::style {

Symbol SymbolTable::intern(std::string_view name) {
    if (name.empty()) {
        return Symbol::None;
    }
    if (consult_static_) {
        if (const Symbol known = find_static_symbol(name); known != Symbol::None) {
            return known;
        }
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
    count_string_op(StringOpKind::InternSymbol);
    count_string_op(StringOpKind::IdentifierString);
    const auto symbol = static_cast<Symbol>(names_.size());
    index_.emplace(std::string_view(names_.back()), symbol);
    return symbol;
}

Symbol SymbolTable::find(std::string_view name) const {
    if (consult_static_) {
        if (const Symbol known = find_static_symbol(name); known != Symbol::None) {
            return known;
        }
    }
    return find_dynamic(name);
}

Symbol SymbolTable::find_dynamic(std::string_view name) const {
    const std::shared_lock lock(mutex_);
    const auto found = index_.find(name);
    return found == index_.end() ? Symbol::None : found->second;
}

std::string_view SymbolTable::name(Symbol symbol) const noexcept {
    if (is_static(symbol)) {
        return consult_static_ ? static_symbol_name(symbol) : std::string_view{};
    }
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
    static SymbolTable* const table = new SymbolTable(true);
    return *table;
}

} // namespace tessera::ui::style
