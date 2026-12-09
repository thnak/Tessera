// SPDX-License-Identifier: MIT
//
// Zero-allocation proof for the build-time name path (ADR-120, slice 1). The global operator
// new/delete pair is replaced exactly as in tests/unit/appfw_observable_allocation.cpp, so a
// measured window that reports no change really did not allocate.
//
// The contract under test, after the generated module's tables are installed:
//   * interning, finding and reading back a name that is in the table allocates nothing;
//   * interning a class string that is in the table allocates nothing;
//   * changing a node's class between build-time handles allocates nothing, on a node that already
//     exists, however often it flips;
//   * the string setter on a known class string allocates nothing either (it finds the handle in
//     the constexpr table), which is what keeps a dynamic class that lands on a known value cheap.
//
// GCC at -O3 inlines the replaced operator new/delete pair into containers and then flags the
// free() inside our operator delete; the pair is intentionally malloc/free.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/class_list.hpp"
#include "tessera/ui/style/static_names.hpp"
#include "tessera/ui/style/symbol.hpp"

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <new>

namespace {

std::size_t g_allocation_count = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "static_names_allocation: %s\n", message);
    }
    return condition;
}

} // namespace

void* operator new(std::size_t size) {
    ++g_allocation_count;
    if (void* const memory = std::malloc(size == 0 ? 1 : size)) {
        return memory;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t size, std::align_val_t alignment) {
    ++g_allocation_count;
    return tessera::detail::aligned_allocate(size, alignment);
}

void operator delete(void* pointer, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void* operator new[](std::size_t size) {
    return ::operator new(size);
}

void operator delete(void* memory) noexcept {
    std::free(memory);
}

void operator delete[](void* memory) noexcept {
    std::free(memory);
}

void operator delete(void* memory, std::size_t /*size*/) noexcept {
    std::free(memory);
}

void operator delete[](void* memory, std::size_t /*size*/) noexcept {
    std::free(memory);
}

namespace {

namespace style = tessera::ui::style;

namespace sym {
inline constexpr style::Symbol card = style::static_symbol("card");
inline constexpr style::Symbol primary = style::static_symbol("primary");
inline constexpr style::Symbol on = style::static_symbol("on");
} // namespace sym

namespace cls {
inline constexpr style::ClassList card = style::static_class_list("card");
inline constexpr style::ClassList card_on = style::static_class_list("card on");
inline constexpr style::ClassList card_primary = style::static_class_list("card primary");
} // namespace cls

inline constexpr std::array<style::StaticSymbolEntry, 3> kSymbols = {
    {{"card", sym::card}, {"primary", sym::primary}, {"on", sym::on}}};
inline constexpr std::array<style::Symbol, 1> kTokensCard = {sym::card};
inline constexpr std::array<style::Symbol, 2> kTokensCardOn = {sym::card, sym::on};
inline constexpr std::array<style::Symbol, 2> kTokensCardPrimary = {sym::card, sym::primary};
inline constexpr std::array<style::StaticClassListEntry, 3> kClasses = {{
    {"card", cls::card, kTokensCard},
    {"card on", cls::card_on, kTokensCardOn},
    {"card primary", cls::card_primary, kTokensCardPrimary},
}};

bool names_allocate_nothing() {
    bool ok = expect(style::install_static_symbols(kSymbols), "symbols install");
    ok = expect(style::install_static_class_lists(kClasses), "class lists install") && ok;

    tessera::ui::Node node(1);
    node.set_class_name(cls::card); // the first write is the node's own, outside the window

    constexpr int kFlips = 10000;
    std::size_t sink = 0;
    const std::size_t before = g_allocation_count;
    for (int i = 0; i < kFlips; ++i) {
        node.set_class_name((i & 1) != 0 ? cls::card_on : cls::card_primary);
        sink += static_cast<std::size_t>(node.class_list());
    }
    const std::size_t after_handles = g_allocation_count;
    for (int i = 0; i < kFlips; ++i) {
        // The string setter lands on a known text: it reads the constexpr table and stores the
        // handle, with no interning.
        node.set_class_name((i & 1) != 0 ? "card on" : "card primary");
        sink += static_cast<std::size_t>(node.class_list());
    }
    const std::size_t after_strings = g_allocation_count;
    for (int i = 0; i < kFlips; ++i) {
        sink += static_cast<std::size_t>(style::symbols().intern("primary"));
        sink += static_cast<std::size_t>(style::symbols().find("card"));
        sink += style::symbols().name(sym::on).size();
        sink += style::class_lists().symbols_of(cls::card_primary).size();
        sink += style::class_lists().text(cls::card_on).size();
    }
    const std::size_t after_names = g_allocation_count;

    ok = expect(after_handles == before, "flipping build-time class handles allocates nothing") &&
         ok;
    ok = expect(after_strings == after_handles,
                "the string setter on a known text allocates nothing") &&
         ok;
    ok = expect(after_names == after_strings,
                "interning, finding and reading known names allocates nothing") &&
         ok;
    ok = expect(node.class_name() == "card on" || node.class_name() == "card primary",
                "the node holds a handle") &&
         ok;
    ok = expect(sink != 0, "the loops ran") && ok;

    // An open name is the documented allocation point: it allocates once, then is a lookup.
    const std::size_t before_open = g_allocation_count;
    (void)style::symbols().intern("an-open-name");
    ok = expect(g_allocation_count > before_open,
                "an unknown name allocates (the open vocabulary)") &&
         ok;
    const std::size_t before_again = g_allocation_count;
    (void)style::symbols().intern("an-open-name");
    ok = expect(g_allocation_count == before_again, "the same open name allocates once") && ok;

    std::printf("static_names_allocation: %d class flips by handle %zu allocations, by string %zu, "
                "%d name lookups %zu\n",
                kFlips, after_handles - before, after_strings - after_handles, kFlips,
                after_names - after_strings);
    return ok;
}

} // namespace

int main() {
    return names_allocate_nothing() ? 0 : 1;
}
