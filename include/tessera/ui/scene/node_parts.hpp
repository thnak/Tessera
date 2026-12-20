// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/detail/cache_line.hpp"
#include "tessera/ui/scene/node_clip.hpp"
#include "tessera/ui/scene/node_identity.hpp"
#include "tessera/ui/scene/node_metadata.hpp"
#include "tessera/ui/scene/node_placement.hpp"
#include "tessera/ui/scene/node_presence.hpp"
#include "tessera/ui/scene/node_scroll.hpp"
#include "tessera/ui/scene/node_scroll_fx.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <new>

// The block a `Node` points to for everything that is not read at every node
// (docs/design/cache-lines.md section 10): one allocation of 64-byte slots, each exactly one cache
// line and aligned to it.
//
//   slot 0  `NodeIdentity`   always: id, names, subtree box, serial, kind, pseudo state, slot mask
//   slot 1  `NodeDecor`      role, automation id, item key, tab index, paint outsets
//   slot 2  `NodePlacement`  transform and z-index
//   slot 3  `NodeScroll`     scroll offset, content size, scrollport insets, animation target
//   slot 4  `NodeMetadata`   the lazy tables: aria, inline style, bindings, component, paint data
//   slot 5  `NodeScrollFx`   scrollbar look and the state of a moving scroller
//   slot 5  `NodeClip`       `clip-path` shape for hit testing (issue #615)
//   slot 6  `NodePresence`   exiting/out-of-flow/wait-hidden state (ADR-139)
//   slot 7  `NodeZoom`       built-in pinch-zoom scale and limits (issue #1861)
//
// Slots 1-4 exist only after the first write that is not the default; the identity slot's mask
// says which, and they are stored in that order with no gaps, so a node with only a transform is
// two lines here, not five. Reading a slot that is not stored answers from a shared default.
// Storing one reallocates the block and moves the slots (they are all trivially relocatable or
// movable), so no reference into the block is valid across a write to the same node; the accessors
// that return values by copy exist for that reason.
namespace tessera::ui {

class NodeParts {
public:
    static constexpr std::size_t kSlotBytes = 64;

    // A block holding the identity slot only.
    [[nodiscard]] static NodeParts* create(NodeId id, std::uint32_t serial);
    static void destroy(NodeParts* parts) noexcept;

    [[nodiscard]] NodeIdentity& identity() noexcept {
        return identity_;
    }
    [[nodiscard]] const NodeIdentity& identity() const noexcept {
        return identity_;
    }

    // The stored slot, or null.
    template<class T> [[nodiscard]] T* find() noexcept {
        return static_cast<T*>(locate(SlotIndex<T>::value));
    }
    template<class T> [[nodiscard]] const T* find() const noexcept {
        return static_cast<const T*>(locate(SlotIndex<T>::value));
    }
    // The stored slot, or a default-constructed one that is shared and never written.
    template<class T> [[nodiscard]] const T& peek() const noexcept {
        if (const T* stored = find<T>()) {
            return *stored;
        }
        static const T kAbsentSlot{};
        return kAbsentSlot;
    }
    // The stored slot; stores a default-constructed one first when it is absent. That may move the
    // block, so `parts` is updated and every earlier reference into it is dead.
    template<class T> [[nodiscard]] static T& ensure(NodeParts*& parts) {
        if (T* stored = parts->find<T>()) {
            return *stored;
        }
        parts = store(parts, SlotIndex<T>::value);
        return *parts->find<T>();
    }

    [[nodiscard]] static constexpr std::size_t block_bytes(unsigned mask) noexcept {
        return kSlotBytes * (1U + static_cast<unsigned>(std::popcount(mask)));
    }

private:
    template<class T> struct SlotIndex;

    // Byte offset of slot `bit` (0-based after the identity) in a block whose mask is `mask`.
    [[nodiscard]] static constexpr std::size_t offset_of(unsigned mask, unsigned bit) noexcept {
        return kSlotBytes * (1U + static_cast<unsigned>(std::popcount(mask & ((1U << bit) - 1U))));
    }
    [[nodiscard]] void* locate(unsigned bit) noexcept;
    [[nodiscard]] const void* locate(unsigned bit) const noexcept;
    // A block with slot `bit` added: the old block is freed and its slots moved.
    [[nodiscard]] static NodeParts* store(NodeParts* old, unsigned bit);

    NodeIdentity identity_;
};

template<> struct NodeParts::SlotIndex<NodeDecor> {
    static constexpr unsigned value = 0;
};
template<> struct NodeParts::SlotIndex<NodePlacement> {
    static constexpr unsigned value = 1;
};
template<> struct NodeParts::SlotIndex<NodeScroll> {
    static constexpr unsigned value = 2;
};
template<> struct NodeParts::SlotIndex<NodeMetadata> {
    static constexpr unsigned value = 3;
};
template<> struct NodeParts::SlotIndex<NodeScrollFx> {
    static constexpr unsigned value = 4;
};
template<> struct NodeParts::SlotIndex<NodeClip> {
    static constexpr unsigned value = 5;
};
template<> struct NodeParts::SlotIndex<NodePresence> {
    static constexpr unsigned value = 6;
};
template<> struct NodeParts::SlotIndex<NodeZoom> {
    static constexpr unsigned value = 7;
};

static_assert(sizeof(NodeParts) <= NodeParts::kSlotBytes, "the first slot is the identity line");
static_assert(sizeof(NodePlacement) <= NodeParts::kSlotBytes &&
                  sizeof(NodeScroll) <= NodeParts::kSlotBytes &&
                  sizeof(NodeMetadata) <= NodeParts::kSlotBytes &&
                  sizeof(NodeScrollFx) <= NodeParts::kSlotBytes &&
                  sizeof(NodeClip) <= NodeParts::kSlotBytes &&
                  sizeof(NodePresence) <= NodeParts::kSlotBytes &&
                  sizeof(NodeZoom) <= NodeParts::kSlotBytes,
              "every slot fits one cache line");

TESSERA_CACHE_LINE_GROUP(NodePlacement);
TESSERA_CACHE_LINE_GROUP(NodeScroll);
TESSERA_CACHE_LINE_GROUP(NodeMetadata);
TESSERA_CACHE_LINE_GROUP(NodeParts);

} // namespace tessera::ui
