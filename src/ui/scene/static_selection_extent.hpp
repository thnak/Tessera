// SPDX-License-Identifier: MIT
//
// Cross-node extent machinery for static-text selection (issue #1326 slice 3c): the shared
// publish / resolve / copy-join helpers the three bridge TUs meet at. Plain data in, plain
// data out (snapshot indices + byte offsets); every text/clipboard/paint type stays behind
// these declarations in `tessera_app`. `static_selection.cpp` (press/drag/copy) and
// `static_selection_select_all.cpp` (Ctrl+A) keep their own presses; this header names what
// they share so the fan-out rules live once.
#pragma once

#include "static_selection_state.hpp"
#include "tessera/ui/scene/static_selection.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

namespace tessera::ui {

// The router-visible extent for the installed extent on `state`: {node=first covered node,
// begin, end, extent=true, scope_first, scope_last} from the BridgeState extent fields.
[[nodiscard]] StaticSelectionRange extent_range_of(const BridgeState& state);

// True when the installed extent tuple equals the last published one (the fan-out gate).
[[nodiscard]] bool extent_unchanged(const BridgeState& state) noexcept;

// Publishes `state`'s extent decorations across every covered node (first: [begin, size),
// middles: [0, size), last: [0, end)), clearing decorations of nodes covered by the previous
// extent but not the new one. A covered node that gained spans (or is gone / no longer a
// candidate) refuses its decoration; when the FIRST or LAST covered node's spans are
// non-empty the whole extent is dropped (controller cleared, decorations cleared, returns
// false) - an endpoint that cannot paint cannot anchor a range. Middle-node span gains
// only drop that entry's segment decoration (its text still copies). Returns true when the
// extent stands. `root` is the scene the ids resolve against.
bool publish_extent(BridgeState& state, Node& root);

// Clears every decoration this bridge published (extent fan-out set plus the single-node
// `decorated_id`), resolving each id under `root`. Resets the published tuple so the next
// publish is never gated as "unchanged".
void clear_all_decorations(BridgeState& state, Node& root);

// Resolves the installed extent's endpoints against live scene texts: the first offset
// clamps down to the first entry's live length, the last offset clamps to the last entry's.
// Returns false when any covered entry is dead (gone or serial mismatch).
[[nodiscard]] bool clamped_extent(const BridgeState& state, const Node& root, std::size_t& begin,
                                  std::size_t& end) noexcept;

// Assembles the clipboard payload for the installed extent (slice 3c copy-join). Per covered
// entry in snapshot order: segment = live text [entry_begin..entry_end) (first/last clamped
// via `clamped_extent` semantics; middles full text). Between blocks exactly one '\n' (block
// stamps from the snapshot); no trailing newline. In collapse modes (white-space normal /
// nowrap) ASCII whitespace trims at each segment's edges; pre modes preserve. Interior
// whitespace is never touched. Returns false - writing nothing - when any covered entry is
// dead, or when the joined payload would exceed `kMaxClipboardBytes` (early size check, never
// truncation). `out` receives the owned joined string on success.
bool join_extent_copy(const BridgeState& state, const Node& root, std::string& out);

} // namespace tessera::ui
