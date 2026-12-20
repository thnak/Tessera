// SPDX-License-Identifier: MIT

#include "tessera/ui/scene/node_parts.hpp"

#include <cstddef>
#include <memory>
#include <utility>

namespace tessera::ui {
namespace {

constexpr std::align_val_t kAlign{NodeParts::kSlotBytes};

// Calls `fn.template operator()<T>()` for each stored-on-demand slot type, in storage order.
template<class Fn> void for_each_slot(Fn&& fn) {
    fn.template operator()<NodeDecor>();
    fn.template operator()<NodePlacement>();
    fn.template operator()<NodeScroll>();
    fn.template operator()<NodeMetadata>();
    fn.template operator()<NodeScrollFx>();
    fn.template operator()<NodeClip>();
    fn.template operator()<NodePresence>();
    fn.template operator()<NodeZoom>();
}

} // namespace

NodeParts* NodeParts::create(NodeId id, std::uint32_t serial) {
    void* raw = ::operator new(kSlotBytes, kAlign);
    auto* parts = ::new (raw) NodeParts();
    parts->identity_.id = id;
    parts->identity_.serial = serial;
    return parts;
}

void NodeParts::destroy(NodeParts* parts) noexcept {
    if (parts == nullptr) {
        return;
    }
    const unsigned mask = parts->identity_.slots;
    for_each_slot([&]<class T>() {
        if (T* stored = parts->find<T>()) {
            std::destroy_at(stored);
        }
    });
    std::destroy_at(parts);
    ::operator delete(parts, block_bytes(mask), kAlign);
}

void* NodeParts::locate(unsigned bit) noexcept {
    const unsigned mask = identity_.slots;
    if ((mask & (1U << bit)) == 0) {
        return nullptr;
    }
    return reinterpret_cast<std::byte*>(this) + offset_of(mask, bit);
}

const void* NodeParts::locate(unsigned bit) const noexcept {
    return const_cast<NodeParts*>(this)->locate(bit);
}

NodeParts* NodeParts::store(NodeParts* old, unsigned bit) {
    const unsigned old_mask = old->identity_.slots;
    const unsigned next_mask = old_mask | (1U << bit);
    void* raw = ::operator new(block_bytes(next_mask), kAlign);
    auto* fresh = ::new (raw) NodeParts(*old);
    fresh->identity_.slots = static_cast<std::uint8_t>(next_mask);
    // The new slot starts at its default; the others are moved over, then their old copies die.
    for_each_slot([&]<class T>() {
        constexpr unsigned kBit = SlotIndex<T>::value;
        void* const target = reinterpret_cast<std::byte*>(raw) + offset_of(next_mask, kBit);
        if (kBit == bit) {
            ::new (target) T();
        } else if (T* stored = old->find<T>()) {
            ::new (target) T(std::move(*stored));
            std::destroy_at(stored);
        }
    });
    std::destroy_at(old);
    ::operator delete(old, block_bytes(old_mask), kAlign);
    return fresh;
}

} // namespace tessera::ui
