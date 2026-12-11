// SPDX-License-Identifier: MIT
//
// The scope snapshot for static-text selection (issue #1326 slice 3a): a plain-data record of
// every selectable text node under a scope root, taken once when a selection gesture starts, so
// later slices (cross-node drags, Ctrl+A) can reason about document order without re-walking the
// scene per pointer move. This is infrastructure only - nothing reads the snapshot to extend a
// selection yet, and capturing one changes no visible behaviour.
//
// The snapshot is deliberately thin: it names nodes by id AND construction serial, and remembers
// each node's byte length and block position, but copies no text and stores no bounds. Virtualized
// rows recycle their containers in place and generated code assigns ids deterministically
// (`base + ordinal`, a hash multiple with no order in it), so a rebuilt node can reappear under
// the SAME id with different text. The serial - assigned fresh at construction from a process-wide
// counter - is what tells "the node the snapshot meant" from "the node now wearing its id"; see
// `validate_scope_offset`.
//
// Order is document order: a preorder walk over `live_children()` (parked subtrees are dormant and
// excluded, exactly as every whole-scene pass excludes them). Ids carry no order, so the walk
// order is the only order there is, and the sorted side table exists purely to make id -> index a
// binary search instead of a linear scan.
//
// Bounds are refusals, never truncations: a scene deeper than `kScopeMaxDepth` or with more than
// `kScopeMaxEntries` candidates yields an empty snapshot (fail soft; single-node selection is
// unaffected because it never reads the snapshot). There is no partial snapshot to misread.
#pragma once

#include "tessera/ui/scene/node_fwd.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace tessera::ui::paint {
class StyleProvider;
}

namespace tessera::ui {

// One selectable text node in document order. `text_bytes` is the painted text length at capture;
// `block_before` marks that this node starts a new block (see the collector). `selectable` is the
// node's `user-select` verdict at capture - always true for emitted entries today (the candidate
// predicate already requires it), kept explicit so a later slice can snapshot the `none` nodes it
// must skip over without rescanning styles. Eight bytes of payload in a 24-byte record: id and
// serial dominate, and the two bools pack into the tail padding.
struct ScopeEntry {
    NodeId id = 0;
    std::uint32_t serial = 0;
    std::uint32_t text_bytes = 0;
    bool block_before = false;
    bool selectable = false;
};

static_assert(sizeof(ScopeEntry) == 24, "ScopeEntry packs to id + serial + length + two bools");

// The collector's refusals: more candidates than fit, or a tree deeper than the walk allows. Both
// mirror the accessibility builder's discipline (kMaxDepth 128 there); the entry cap keeps a
// pathological scene from turning a press into an O(scene) allocation storm.
inline constexpr std::size_t kScopeMaxEntries = 8192;
inline constexpr std::size_t kScopeMaxDepth = 128;

// A captured scope: entries in document (preorder) order plus a sorted-by-id side table of
// indices into it, rebuilt per capture. Storage is cleared and refilled per capture, never
// shrunk, so repeated gestures reuse the capacity (the A11ySnapshot clear-keeps-capacity pattern).
struct ScopeSnapshot {
    std::vector<ScopeEntry> entries;
    // (id -> entry index), sorted by id ascending. Ids are unique within a snapshot by
    // construction: the collector refuses a second entry for an id it has already emitted (see
    // the collector), so the table is a strict key set for binary search.
    std::vector<std::pair<NodeId, std::uint32_t>> by_id;

    void clear() noexcept {
        entries.clear();
        by_id.clear();
    }
    [[nodiscard]] bool empty() const noexcept {
        return entries.empty();
    }
    // The entry index for `id`, or nullopt when the snapshot does not name it.
    [[nodiscard]] std::optional<std::uint32_t> index_of(NodeId id) const;
};

// Walks `root` (the node itself included) in preorder over live children and fills `out` with one
// entry per static-selection candidate (the same predicate slice 2 uses: Text kind, painted
// non-empty text, no spans, `user-select` allows). `styles` resolves computed styles for the
// block-boundary rule; null resolves against an empty style (every node's display is the initial
// `inline`, so the snapshot has at most the first entry flagged).
//
// `block_before` is stamped on the first emitted entry and on every entry whose nearest
// block-level ancestor differs from the previous emitted entry's: the node's own computed display
// if it is block-level, else the nearest ancestor's block-level display, compared by node identity
// (a block box is a node, not a keyword - two sibling blocks have different displays to compare).
// Block-level means the keyword is one of block/flex/grid/table/table-cell/table-caption/
// list-item/flow-root; `inline` (the initial value), `none`, `contents` and the table-internal
// roles (row, row-group, column...) never form a block ancestor - a `contents` wrapper is
// transparent to its children in CSS, and internal roles flow into the table's block. The walk
// carries the current block ancestor down and resolves one node's display at most once per
// capture, so the cost is one style lookup per visited node (never per frame - capture runs at
// gesture start, gated to presses that started a selection), i.e. O(scene) worst case but with
// no per-candidate ancestor rescans.
//
// Refuses (leaves `out` empty, returns false) when the tree exceeds `kScopeMaxDepth`, when more
// than `kScopeMaxEntries` candidates appear, or when two candidates share an id. Returns true and
// the snapshot otherwise; an empty-but-valid snapshot (a scope with no candidates) also returns
// true. `out` is cleared first either way, and its capacity is retained.
bool collect_scope_snapshot(ScopeSnapshot& out, const Node& root, paint::StyleProvider* styles);

// What a snapshot entry's promised offset means against the live scene.
struct ScopeValidation {
    // The entry's node is gone, or a different node now wears its id (serial mismatch). The
    // segment is dead: a later slice drops it and keeps going.
    bool alive = false;
    // The offset clamped to the node's live text length (the entry's own `text_bytes` when the
    // node is alive and unchanged). Meaningful only when `alive`.
    std::size_t clamped_offset = 0;
};

// Resolves one snapshot entry against the live scene: finds `entry.id` under `root`; gone or
// serial-mismatched is dead. Alive resolves the id to the live node, whose current text length
// clamps the caller's offset (the EditBuffer::clamp_selection precedent): text that grew keeps
// the offset, text that shrank clamps to the new end. Bit-exactness with the captured node is the
// serial's job, not this function's - it does not re-check candidacy, spans or `user-select`,
// because the disruptive cases (rebuild, shrink) are exactly what the serial and the clamp cover,
// and a later slice decides what a now-unselectable node means for its segment.
[[nodiscard]] ScopeValidation validate_scope_offset(const ScopeSnapshot& snapshot, const Node& root,
                                                    std::uint32_t entry_index, std::size_t offset);

} // namespace tessera::ui
