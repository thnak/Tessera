// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/scene/structure_journal.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tessera::ui::layout {

struct LayoutApplyResult {
    std::size_t applied = 0;
    std::size_t missing = 0;
    std::size_t extra = 0;
};

LayoutApplyResult apply_layout(const LayoutResult& result, Node& root);

// Same, and appends to `resized` (cleared first) the topmost nodes whose box WIDTH or HEIGHT
// changed. Position alone is not a size change. "Topmost" means no ancestor is listed: the scoped
// style sync walks each listed node's whole subtree, so listing a descendant too would visit it
// twice and a full-window resize would otherwise cost nodes x depth. The size is what the style
// sync reads from the box (a percentage transform origin resolves against it), so a node outside
// this list and outside the restyled roots has nothing to re-apply. The vector keeps its capacity
// between frames.
LayoutApplyResult apply_layout(const LayoutResult& result, Node& root,
                               std::vector<const Node*>& resized);

// `apply_layout` for a caller that applies every result it is handed to the same scene
// (`LayoutResult::changed`): only the boxes the result lists are written, and `resized` is built
// from those. `base_valid` is the caller's word that the scene still holds what the previous
// result left in it (same root, same scene structure, that result was applied). Without it, or when
// the result says everything changed, or when the scene does not match the boxes, this is
// `apply_layout`. `applied` counts the boxes written.
LayoutApplyResult apply_layout_changes(const LayoutResult& result, Node& root,
                                       std::vector<const Node*>& resized, bool base_valid);

// Scratch for `structure_changes_covered`; kept by the caller so a steady frame allocates nothing.
struct StructureCoverScratch {
    std::vector<StructureChange> changes;
    std::vector<std::uint64_t> ids;
    std::vector<std::uint64_t> listed;
};

// Whether an incremental apply may follow structural changes: `result` is a patched result
// (`changed_all` false) and every node inserted into a scene since the structure journal cursor
// `since` has its box listed in `result.changed`, so the apply writes it. Removed nodes need
// nothing. An insert the result does not list (a node replaced by another with the same id and the
// same box, say) is a node the apply would leave with default bounds, and an unreadable cursor (the
// journal overflowed) proves nothing: both answer false and the caller applies in full. The journal
// is process-wide, so another scene's inserts also answer false, which only costs the full apply.
[[nodiscard]] bool structure_changes_covered(const LayoutResult& result, std::uint64_t since,
                                             StructureCoverScratch& scratch);

} // namespace tessera::ui::layout
