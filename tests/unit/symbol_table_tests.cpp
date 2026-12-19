// SPDX-License-Identifier: MIT
//
// The symbol table of ADR-086 (slice 1): interning is idempotent, symbols are dense and never
// reused, `find` never interns, `name` round-trips, and views handed out survive growth.
//
// Deterministic: no clock, no GPU, no font.

#include "tessera/foundation/value/class_list.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::ui::style::Symbol;
using tessera::ui::style::SymbolTable;

int failures = 0;

void expect(bool condition, const char* what) {
    if (!condition) {
        tessera::testing::err() << "symbol_table: " << what << '\n';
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

    // Class lists (ADR-086 slice 4): equal text is one handle, tokens split once into symbols.
    tessera::ui::style::ClassListTable lists;
    using tessera::ui::style::ClassList;
    expect(lists.intern("") == ClassList::None && lists.intern(" \t\n") == ClassList::None,
           "blank text is None");
    const ClassList row = lists.intern("row  flex\titems-center");
    expect(row != ClassList::None && lists.intern("row  flex\titems-center") == row,
           "equal text is one handle");
    expect(lists.size() == 1, "a repeat adds no entry");
    expect(lists.text(row) == "row  flex\titems-center", "the text is kept verbatim");
    const auto tokens = lists.symbols_of(row);
    expect(tokens.size() == 3 && tessera::ui::style::symbols().name(tokens[0]) == "row" &&
               tessera::ui::style::symbols().name(tokens[2]) == "items-center",
           "tokens are split in source order");
    expect(tokens[1] == tessera::ui::style::symbols().intern("flex"),
           "tokens are the process symbols");
    expect(lists.symbols_of(ClassList::None).empty() && lists.text(ClassList::None).empty(),
           "None has no tokens");
    expect(lists.intern("flex row") != row, "a different order is a different value");

    if (failures == 0) {
        tessera::testing::out() << "symbol_table: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
