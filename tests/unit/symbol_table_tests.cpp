// SPDX-License-Identifier: MIT
//
// The symbol table of ADR-086 (slice 1): interning is idempotent, symbols are dense and never
// reused, `find` never interns, `name` round-trips, and views handed out survive growth.
//
// Deterministic: no clock, no GPU, no font.

#include "tessera/ui/style/symbol.hpp"

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::ui::style::Symbol;
using tessera::ui::style::SymbolTable;

int failures = 0;

void expect(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "symbol_table: " << what << '\n';
        ++failures;
    }
}

} // namespace

int main() {
    SymbolTable table;
    expect(table.intern("") == Symbol::None, "the empty name is None");
    expect(table.size() == 0, "None takes no entry");

    const Symbol card = table.intern("card");
    const Symbol primary = table.intern("primary");
    expect(card != Symbol::None && primary != Symbol::None, "a name gets a symbol");
    expect(card != primary, "distinct names get distinct symbols");
    expect(table.intern("card") == card, "interning twice answers the same symbol");
    expect(table.intern(std::string("card")) == card, "the answer does not depend on the storage");
    expect(table.size() == 2, "a repeat adds no entry");

    expect(table.find("primary") == primary, "find answers an interned name");
    expect(table.find("absent") == Symbol::None, "find answers None for a stranger");
    expect(table.size() == 2, "find never interns");

    expect(table.name(card) == "card", "name round-trips");
    expect(table.name(Symbol::None).empty(), "None has no text");
    expect(table.name(static_cast<Symbol>(999)).empty(), "a foreign symbol has no text");

    // Growth must not move what an earlier symbol points at, and must keep every id stable.
    const std::string_view kept = table.name(card);
    std::vector<Symbol> many;
    for (int i = 0; i < 5000; ++i) {
        many.push_back(table.intern("name-" + std::to_string(i)));
    }
    expect(table.name(card) == "card" && table.name(card).data() == kept.data(),
           "growth leaves earlier names in place");
    expect(table.intern("card") == card, "growth leaves earlier symbols valid");
    bool dense = true;
    for (int i = 0; i < 5000; ++i) {
        dense =
            dense && table.name(many[static_cast<std::size_t>(i)]) == "name-" + std::to_string(i);
    }
    expect(dense, "every symbol still names its string after growth");
    expect(table.size() == 5002, "the table holds exactly the distinct names");

    if (failures == 0) {
        std::cout << "symbol_table: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
