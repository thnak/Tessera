// SPDX-License-Identifier: MIT
//
// Build-time names (ADR-120, slice 1): the constexpr symbol and class-list tables a generated
// module installs, and the agreement between a generated constant and the string path.
//
// Deterministic: no clock, no GPU, no font.

#include "tessera/foundation/value/class_list.hpp"
#include "tessera/foundation/value/static_names.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"

#include <array>
#include <cstdint>
#include <string_view>

namespace {

namespace style = tessera::ui::style;
using style::ClassList;
using style::Symbol;

int failures = 0;

void expect(bool condition, const char* what) {
    if (!condition) {
        tessera::testing::err() << "static_names: " << what << '\n';
        ++failures;
    }
}

// What a generated module holds: constants for the names, constexpr tables, token arrays.
namespace gen {

namespace sym {
inline constexpr Symbol card = style::static_symbol("card");
inline constexpr Symbol primary = style::static_symbol("primary");
inline constexpr Symbol on = style::static_symbol("on");
inline constexpr Symbol hero = style::static_symbol("hero");
} // namespace sym

namespace cls {
inline constexpr ClassList card = style::static_class_list("card");
inline constexpr ClassList card_primary = style::static_class_list("card primary");
inline constexpr ClassList card_on = style::static_class_list("card on");
} // namespace cls

inline constexpr std::array<style::StaticSymbolEntry, 4> kSymbols = {
    {{"on", sym::on}, {"card", sym::card}, {"hero", sym::hero}, {"primary", sym::primary}}};

inline constexpr std::array<Symbol, 1> kTokensCard = {sym::card};
inline constexpr std::array<Symbol, 2> kTokensCardPrimary = {sym::card, sym::primary};
inline constexpr std::array<Symbol, 2> kTokensCardOn = {sym::card, sym::on};
inline constexpr std::array<style::StaticClassListEntry, 3> kClasses = {{
    {"card primary", cls::card_primary, kTokensCardPrimary},
    {"card", cls::card, kTokensCard},
    {"card on", cls::card_on, kTokensCardOn},
}};

} // namespace gen

static_assert(gen::sym::card != Symbol::None && gen::sym::card != gen::sym::primary,
              "distinct names are distinct constants");
static_assert(style::is_static(gen::sym::card) && style::is_static(gen::cls::card),
              "a build-time id carries the static bit");
static_assert(style::static_symbol("") == Symbol::None, "the empty name is None");
static_assert(style::static_class_list("  \t") == ClassList::None, "blank text is None");
static_assert(style::kSymbol<"card"> == gen::sym::card &&
                  style::kClassList<"card on"> == gen::cls::card_on,
              "the template constants equal the function results");

} // namespace

int main() {
    // Before the install nothing is static, and a name still interns dynamically.
    expect(style::static_symbol_count() == 0 && style::static_class_list_count() == 0,
           "no table before the install");
    expect(style::symbols().name(gen::sym::card).empty(), "an uninstalled static id has no name");

    expect(style::install_static_symbols(gen::kSymbols), "the symbol table installs");
    expect(style::install_static_class_lists(gen::kClasses), "the class table installs");
    expect(style::install_static_symbols(gen::kSymbols), "installing twice is a no-op");
    expect(style::static_symbol_count() == 4 && style::static_class_list_count() == 3,
           "the registry counts both tables once");

    // The string path and the constant agree.
    expect(style::symbols().intern("card") == gen::sym::card, "intern answers the constant");
    expect(style::symbols().find("primary") == gen::sym::primary, "find answers the constant");
    expect(style::symbols().name(gen::sym::hero) == "hero", "name reads the constexpr table");
    expect(style::symbols().size() == 0, "a static name takes no dynamic entry");
    const Symbol dynamic = style::symbols().intern("not-in-the-table");
    expect(dynamic != Symbol::None && !style::is_static(dynamic),
           "an open name interns dynamically");
    expect(style::symbols().name(dynamic) == "not-in-the-table", "and reads back");

    expect(style::class_lists().intern("card primary") == gen::cls::card_primary,
           "the class string interns to the constant");
    expect(style::class_lists().text(gen::cls::card_on) == "card on", "text reads the table");
    const auto tokens = style::class_lists().symbols_of(gen::cls::card_primary);
    expect(tokens.size() == 2 && tokens[0] == gen::sym::card && tokens[1] == gen::sym::primary,
           "the tokens are the constant symbols");
    expect(style::class_lists().size() == 0, "a static class list takes no dynamic entry");
    // Whitespace is part of the spelling, as it is for the dynamic table: two handles, equal
    // tokens.
    const ClassList spaced = style::class_lists().intern("card  primary");
    expect(spaced != gen::cls::card_primary && !style::is_static(spaced),
           "spelling keys the handle");
    const auto spaced_tokens = style::class_lists().symbols_of(spaced);
    expect(spaced_tokens.size() == 2 && spaced_tokens[0] == gen::sym::card &&
               spaced_tokens[1] == gen::sym::primary,
           "a dynamic list of static names holds the static symbols");

    // An entry that gives a held id another name is refused.
    static constexpr std::array<style::StaticSymbolEntry, 1> kBad = {
        {{"not-card", gen::sym::card}}};
    expect(!style::install_static_symbols(kBad), "an entry whose id is another name's is refused");
    expect(style::static_symbol_count() == 4, "a refused entry leaves the registry alone");
    // A name already interned dynamically cannot become static after the fact.
    static constexpr std::array<style::StaticSymbolEntry, 1> kLate = {
        {{"not-in-the-table", style::static_symbol("not-in-the-table")}}};
    expect(!style::install_static_symbols(kLate), "a name interned earlier refuses the install");

    // Nodes: the handle overload and the string overload land on the same state.
    tessera::ui::Node first(1);
    tessera::ui::Node second(2);
    first.set_class_name(gen::cls::card_primary);
    second.set_class_name("card primary");
    expect(first.class_list() == second.class_list(), "both setters give one handle");
    expect(first.class_name() == "card primary", "class_name reads back");
    first.clear_dirty(tessera::ui::Dirty::All);
    first.set_class_name(gen::cls::card_primary);
    expect(!tessera::ui::has_flag(first.dirty(), tessera::ui::Dirty::Style),
           "re-stating the handle marks nothing");
    first.set_class_name(gen::cls::card_on);
    expect(tessera::ui::has_flag(first.dirty(), tessera::ui::Dirty::Style),
           "a different handle marks style");

    return failures == 0 ? 0 : 1;
}
