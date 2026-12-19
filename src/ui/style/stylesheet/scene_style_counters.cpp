// SPDX-License-Identifier: MIT
//
// Counter snapshots for `content: counter()`/`counters()` (issue #1005, docs/design/counters.md).
// The scene is walked once per style generation in document order; each node's in-scope counter
// values are cached, and the paint pass resolves a `::marker`'s `content` against that snapshot.
// Nothing here runs per paint frame.

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"
#include "tessera/ui/style/text/counters.hpp"

#include <string_view>

namespace tessera::ui::style {
namespace {

std::string_view property_of(const ComputedStyle& style, std::string_view name) {
    const StyleValue value = style.find(name);
    return value == nullptr ? std::string_view{} : std::string_view(*value);
}

} // namespace

std::optional<std::string> SceneStyleTree::resolve_marker_content(const CompiledStyleSheet& sheet,
                                                                  const Node& node,
                                                                  std::string_view content) {
    if (!counters_valid_) {
        build_counter_cache(sheet);
    }
    const std::size_t slot = slots_.find(&node);
    if (slot == kNoSlot) {
        return std::nullopt;
    }
    const auto found = counter_snapshots_.find(slot);
    if (found == counter_snapshots_.end()) {
        return std::nullopt;
    }
    const SnapshotLookup lookup(found->second);
    return resolve_content(content, lookup);
}

void SceneStyleTree::build_counter_cache(const CompiledStyleSheet& sheet) {
    counters_valid_ = true;
    counter_snapshots_.clear();
    if (!sheet.has_counter_features() || slots_.size() == 0) {
        return;
    }
    counter_snapshots_.reserve(slots_.live_count());
    CounterScope scope;
    build_counter_node(sheet, 0, 0, scope);
}

void SceneStyleTree::build_counter_node(const CompiledStyleSheet& sheet, std::size_t slot,
                                        std::size_t depth, CounterScope& scope) {
    if (depth > kMaxStyleTreeDepth || slot == kNoSlot || !slots_.live(slot)) {
        return;
    }
    const ComputedStyle& style = resolve_slot(sheet, slot);
    scope.apply(property_of(style, "counter-reset"), property_of(style, "counter-set"),
                property_of(style, "counter-increment"), depth);
    // A copy of the stack, not a reference: later nodes increment the same instances in place, and
    // this node's content must keep the value it saw.
    counter_snapshots_.emplace(slot, scope.instances());
    for (const std::uint32_t child : slots_.children(slot)) {
        build_counter_node(sheet, child, depth + 1, scope);
    }
    // A counter created at this depth stays in scope for this node's following siblings; only the
    // instances created deeper end here (CSS Lists 3 counter scope).
    scope.pop_depth(depth);
}

} // namespace tessera::ui::style
