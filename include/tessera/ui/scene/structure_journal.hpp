// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_types.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tessera::ui {

enum class StructureOp : std::uint8_t { Insert, Remove };

// One child gained or lost by a parent (ADR-089). `index` is the child's position among the
// parent's children: after the insert for `Insert`, before the removal for `Remove`.
struct StructureChange {
    NodeId parent = 0;
    NodeId child = 0;
    std::uint32_t index = 0;
    StructureOp op = StructureOp::Insert;
};

// A bounded record of the scene's structural changes, so a consumer can ask "which parents changed
// since I last looked" instead of rebuilding because "something changed shape anywhere".
//
// Process-wide like `scene_structure_epoch()`, which is derived from it: the epoch is `head()`, so
// every consumer that has not migrated keeps working unchanged. A change is appended by the one set
// of mutators on `Node` (add, insert and remove a child). Records carry node ids, and ids are not
// unique across scenes, so a consumer ignores the records whose parent it does not own.
//
// The window is the last `kCapacity` records. A consumer whose cursor fell out of it, or that was
// never valid, gets `false` from `read_since` and does what it did before the journal existed (a
// whole rebuild); a burst can therefore never be worse than today by more than the cost of
// recording. Thread-safe: writers take a short lock, `head()` is a lock-free read.
class StructureJournal {
public:
    using Cursor = std::uint64_t;

    static constexpr std::size_t kCapacity = 4096;

    // The cursor for "nothing recorded yet seen": the number of changes ever recorded.
    [[nodiscard]] Cursor head() const noexcept;

    // Replaces `out` with the changes recorded after `cursor`, oldest first, and returns true. An
    // up-to-date cursor yields an empty `out` and true. Returns false, with `out` empty, when the
    // cursor is older than the window or newer than the head (a stale or foreign cursor): the
    // caller must treat the whole scene as changed. The caller owns `out`, so a steady consumer
    // reuses one vector and allocates nothing.
    [[nodiscard]] bool read_since(Cursor cursor, std::vector<StructureChange>& out) const;

    // For tests: the number of records ever dropped from the window.
    [[nodiscard]] std::uint64_t dropped() const noexcept;
};

// The process-wide journal.
[[nodiscard]] const StructureJournal& scene_structure_journal() noexcept;

// Called by the `Node` mutators; not for general use.
void record_structure_change(const StructureChange& change) noexcept;

} // namespace tessera::ui
