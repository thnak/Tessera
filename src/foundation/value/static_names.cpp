// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/static_names.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>

namespace tessera::ui::style {
namespace {

// Open addressing over constant-initialised atomic pointers: no static-init-order hazard and no
// allocation. A slot is written once, under `g_install_mutex`, with a release store; a reader
// probes with acquire loads until a null slot and never takes a lock. The capacity is a power of
// two and an install is refused at three quarters full, so every probe ends.
constexpr std::size_t kSymbolSlots = 32768;
constexpr std::size_t kClassSlots = 16384;

template<class Entry, std::size_t Slots> struct Registry {
    std::array<std::atomic<const Entry*>, Slots> slots{};
    std::atomic<std::size_t> count{0};
};

Registry<StaticSymbolEntry, kSymbolSlots> g_symbols;
Registry<StaticClassListEntry, kClassSlots> g_class_lists;
std::mutex g_install_mutex;

[[nodiscard]] constexpr std::size_t slot_of(std::uint32_t id, std::size_t slots) noexcept {
    // An id is already a hash, but its top bit is always set: fold it away and spread the rest.
    return (static_cast<std::size_t>((id & ~kStaticBit) * 0x9E3779B1U) >> 7U) & (slots - 1);
}

enum class Insert : std::uint8_t { Added, Present, Conflict, Full };

// `id_of` reads an entry's id; `same` says whether a held entry with the new entry's id is the
// same name.
template<std::size_t Slots, class Entry, class IdOf, class Same>
Insert insert(Registry<Entry, Slots>& registry, const Entry& entry, IdOf id_of, Same same) {
    const std::uint32_t id = id_of(entry);
    std::size_t index = slot_of(id, Slots);
    while (const Entry* held = registry.slots[index].load(std::memory_order_relaxed)) {
        if (held == &entry) {
            return Insert::Present;
        }
        if (id_of(*held) == id) {
            return same(*held, entry) ? Insert::Present : Insert::Conflict;
        }
        index = (index + 1) & (Slots - 1);
    }
    const std::size_t count = registry.count.load(std::memory_order_relaxed);
    if (count + 1 > Slots / 4 * 3) {
        return Insert::Full;
    }
    registry.slots[index].store(&entry, std::memory_order_release);
    registry.count.store(count + 1, std::memory_order_relaxed);
    return Insert::Added;
}

template<std::size_t Slots, class Entry, class Matches>
const Entry* probe(const Registry<Entry, Slots>& registry, std::uint32_t id, Matches matches) {
    std::size_t index = slot_of(id, Slots);
    while (const Entry* held = registry.slots[index].load(std::memory_order_acquire)) {
        if (matches(*held)) {
            return held;
        }
        index = (index + 1) & (Slots - 1);
    }
    return nullptr;
}

} // namespace

bool install_static_symbols(std::span<const StaticSymbolEntry> entries) {
    const std::lock_guard lock(g_install_mutex);
    for (const StaticSymbolEntry& entry : entries) {
        if (entry.symbol != static_symbol(entry.name)) {
            return false; // the constant does not belong to this name
        }
        // A name interned dynamically earlier holds a dense id the constant would disagree with.
        if (symbols().find_dynamic(entry.name) != Symbol::None) {
            return false;
        }
        const Insert result = insert(
            g_symbols, entry,
            [](const StaticSymbolEntry& e) { return static_cast<std::uint32_t>(e.symbol); },
            [](const StaticSymbolEntry& held, const StaticSymbolEntry& added) {
                return held.name == added.name;
            });
        if (result == Insert::Conflict || result == Insert::Full) {
            return false;
        }
    }
    return true;
}

bool install_static_class_lists(std::span<const StaticClassListEntry> entries) {
    const std::lock_guard lock(g_install_mutex);
    for (const StaticClassListEntry& entry : entries) {
        if (entry.handle != static_class_list(entry.text)) {
            return false;
        }
        if (class_lists().find_dynamic(entry.text) != ClassList::None) {
            return false;
        }
        const Insert result = insert(
            g_class_lists, entry,
            [](const StaticClassListEntry& e) { return static_cast<std::uint32_t>(e.handle); },
            [](const StaticClassListEntry& held, const StaticClassListEntry& added) {
                return held.text == added.text;
            });
        if (result == Insert::Conflict || result == Insert::Full) {
            return false;
        }
    }
    return true;
}

bool install_static_names_or_terminate(
    std::span<const StaticSymbolEntry> symbol_entries,
    std::span<const StaticClassListEntry> class_entries) noexcept {
    if (install_static_symbols(symbol_entries) && install_static_class_lists(class_entries)) {
        return true;
    }
    std::fputs(
        "tessera: the build-time name tables disagree with each other or with names interned "
        "before start-up (ADR-120); regenerate the project or rename the colliding names\n",
        stderr);
    std::abort();
}

std::size_t static_symbol_count() noexcept {
    return g_symbols.count.load(std::memory_order_acquire);
}

std::size_t static_class_list_count() noexcept {
    return g_class_lists.count.load(std::memory_order_acquire);
}

Symbol find_static_symbol(std::string_view name) noexcept {
    const Symbol id = static_symbol(name);
    if (id == Symbol::None) {
        return Symbol::None;
    }
    const StaticSymbolEntry* held =
        probe(g_symbols, static_cast<std::uint32_t>(id),
              [&](const StaticSymbolEntry& e) { return e.symbol == id; });
    return held != nullptr && held->name == name ? id : Symbol::None;
}

std::string_view static_symbol_name(Symbol symbol) noexcept {
    const StaticSymbolEntry* held =
        probe(g_symbols, static_cast<std::uint32_t>(symbol),
              [&](const StaticSymbolEntry& e) { return e.symbol == symbol; });
    return held == nullptr ? std::string_view{} : held->name;
}

ClassList find_static_class_list(std::string_view text) noexcept {
    const ClassList handle = static_class_list(text);
    if (handle == ClassList::None) {
        return ClassList::None;
    }
    const StaticClassListEntry* held =
        probe(g_class_lists, static_cast<std::uint32_t>(handle),
              [&](const StaticClassListEntry& e) { return e.handle == handle; });
    return held != nullptr && held->text == text ? handle : ClassList::None;
}

const StaticClassListEntry* static_class_list_entry(ClassList list) noexcept {
    return probe(g_class_lists, static_cast<std::uint32_t>(list),
                 [&](const StaticClassListEntry& e) { return e.handle == list; });
}

} // namespace tessera::ui::style
