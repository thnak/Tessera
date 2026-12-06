// SPDX-License-Identifier: MIT
//
// Prints the memory layout of the per-node objects the whole-tree passes (style tree, layout input,
// scene sync, animation/interaction walks, paint, accessibility) touch: sizeof, alignof, how many
// 64-byte cache lines one object spans, and the offset of the fields that matter. A hot object over
// 64 bytes, or a hot field that straddles a line, costs an extra cache miss per node per pass.
//
// Output is plain text, one line per type or field, stable enough to diff between compilers and
// commits. Usage: tessera_layout_dump > layout.txt
//
// The dump reaches private members (`#define private public` after the standard headers) because
// the types it measures are module internals; nothing here is linked into a product.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

// Reaches the retained cache's internals from a diagnostic tool; clang flags redefining keywords.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wkeyword-macro"
#endif
#define private public
#define protected public
#include "layout_retained.hpp"
#include "tessera/ui/accessibility/a11y_tree.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/paint/paint_cache.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/cascade.hpp"
#include "tessera/ui/style/matched_style_memo.hpp"
#include "tessera/ui/style/scene_style.hpp"
#include "tessera/ui/style/selector_match.hpp"
#include "tessera/ui/style/style_defaults.hpp"
#include "tessera/ui/style/sync_memo.hpp"
#undef private
#undef protected
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#elif defined(__clang__)
#pragma clang diagnostic ignored "-Winvalid-offsetof"
#endif

namespace {

constexpr std::size_t kLine = 64;

void type_line(const char* name, std::size_t size, std::size_t align) {
    const std::size_t lines = (size + kLine - 1) / kLine;
    std::printf("type  %-62s size=%-5zu align=%-3zu lines=%zu%s\n", name, size, align, lines,
                size > kLine ? "  OVER-64" : "");
}

void field_line(const char* type, const char* member, std::size_t offset, std::size_t size) {
    const std::size_t first = offset / kLine;
    const std::size_t last = (offset + (size == 0 ? 1 : size) - 1) / kLine;
    std::printf("field %-62s offset=%-5zu size=%-5zu line=%zu%s\n",
                (std::string(type) + "::" + member).c_str(), offset, size, first,
                first != last ? "  STRADDLES" : "");
}

} // namespace

#define TYPE(T) type_line(#T, sizeof(T), alignof(T))
#define NAMED(label, ...) type_line(label, sizeof(__VA_ARGS__), alignof(__VA_ARGS__))
#define FIELD(T, m) field_line(#T, #m, offsetof(T, m), sizeof(T::m))

int main() {
    using namespace tessera;
    using namespace tessera::ui;
    std::printf("# compiler: %s\n",
#if defined(_MSC_VER) && !defined(__clang__)
                "msvc "
#elif defined(__clang__)
                "clang " __VERSION__
#else
                "gcc " __VERSION__
#endif
    );
    std::printf("# sizeof(void*)=%zu cache line=%zu\n", sizeof(void*), kLine);

    std::puts("\n## standard-library building blocks");
    TYPE(std::string);
    TYPE(std::string_view);
    NAMED("std::pair<std::string, std::string>   (a style delta entry)",
          std::pair<std::string, std::string>);
    NAMED("std::pair<std::string_view, std::string_view>   (ComputedStyle::Entry)",
          std::pair<std::string_view, std::string_view>);
    TYPE(std::shared_ptr<int>);
    TYPE(std::vector<int>);
    TYPE(std::unique_ptr<int>);
    NAMED("std::pair<const unsigned long, std::uint64_t> (map value; node adds a next ptr)",
          std::pair<const unsigned long, std::uint64_t>);

    std::puts("\n## scene node");
    TYPE(ui::Node);
    FIELD(ui::Node, parent_);
    FIELD(ui::Node, children_);
    FIELD(ui::Node, bounds_);
    FIELD(ui::Node, hints_);
    FIELD(ui::Node, dirty_);
    FIELD(ui::Node, subtree_dirty_);
    FIELD(ui::Node, input_);
    FIELD(ui::Node, scroll_style_);
    FIELD(ui::Node, parts_);
    // The slots behind `parts_` (node_parts.hpp): one cache line each, stored on demand.
    TYPE(ui::NodeIdentity);
    TYPE(ui::NodeDecor);
    TYPE(ui::NodePlacement);
    TYPE(ui::NodeScroll);
    TYPE(ui::NodeMetadata);

    std::puts("\n## style");
    TYPE(ui::style::ComputedStyle);
    TYPE(ui::style::ComputedStyle::Storage);
    FIELD(ui::style::ComputedStyle::Storage, entries);
    FIELD(ui::style::ComputedStyle::Storage, custom);
    FIELD(ui::style::ComputedStyle::Storage, defaults);
    FIELD(ui::style::ComputedStyle::Storage, derived);
    TYPE(ui::style::ComputedStyle::Entries::value_type);
    TYPE(ui::style::ComputedStyle::Entry);
    TYPE(ui::style::ComputedStyle::Properties::const_iterator);
    TYPE(ui::style::StyleDefaults);
    TYPE(ui::style::StyleDefaults::Slot);
    NAMED("StyleDefaults index entry pair<string_view, uint16_t>",
          std::pair<std::string_view, std::uint16_t>);
    TYPE(ui::style::MatchedStyleMemo::Item);
    TYPE(ui::style::SelectorMatch);
    TYPE(ui::style::StyleNode);
    FIELD(ui::style::StyleNode, tag);
    FIELD(ui::style::StyleNode, id);
    FIELD(ui::style::StyleNode, classes);
    FIELD(ui::style::StyleNode, links_);
    FIELD(ui::style::StyleNode, parent);
    FIELD(ui::style::StyleNode, host);
    FIELD(ui::style::StyleNode, state);
    TYPE(ui::style::SceneStyleTree::Entry);
    FIELD(ui::style::SceneStyleTree::Entry, view);
    TYPE(ui::style::SceneStyleTree::ContainerRef);

    std::puts("\n## per-node tables of the whole-tree passes");
    TYPE(ui::style::SyncMemo::Entry);
    FIELD(ui::style::SyncMemo::Entry, style);
    FIELD(ui::style::SyncMemo::Entry, width);
    FIELD(ui::style::SyncMemo::Entry, generation);
    NAMED("unordered_map<NodeId, SyncMemo::Entry> value_type",
          std::pair<const NodeId, ui::style::SyncMemo::Entry>);
    TYPE(ui::frame::StyleBaseline);
    FIELD(ui::frame::StyleBaseline, identity);
    FIELD(ui::frame::StyleBaseline, style);
    FIELD(ui::frame::StyleBaseline, generation);
    FIELD(ui::frame::StyleBaseline, opacity_present);
    NAMED("unordered_map<NodeId, StyleBaseline> value_type",
          std::pair<const NodeId, ui::frame::StyleBaseline>);

    std::puts("\n## layout");
    TYPE(ui::layout::LayoutInput);
    FIELD(ui::layout::LayoutInput, id);
    FIELD(ui::layout::LayoutInput, style);
    FIELD(ui::layout::LayoutInput, children);
    TYPE(ui::layout::LayoutBox);
    FIELD(ui::layout::LayoutBox, id);
    FIELD(ui::layout::LayoutBox, bounds);
    FIELD(ui::layout::LayoutBox, content_insets);
    FIELD(ui::layout::LayoutBox, text_fit);
    TYPE(ui::layout::LayoutReadModel::Entry);
    TYPE(ui::layout::detail::RetainedNode);
    FIELD(ui::layout::detail::RetainedNode, node);
    FIELD(ui::layout::detail::RetainedNode, id);
    FIELD(ui::layout::detail::RetainedNode, children);
    FIELD(ui::layout::detail::RetainedNode, parent);
    FIELD(ui::layout::detail::RetainedNode, first_box);
    FIELD(ui::layout::detail::RetainedNode, aux);
    TYPE(ui::layout::detail::RetainedWalk);
    TYPE(ui::layout::detail::RetainedBox);
    TYPE(ui::layout::detail::RetainedText);
    TYPE(ui::layout::detail::RetainedStyle);
    TYPE(ui::layout::detail::RetainedLists);

    std::puts("\n## paint and accessibility");
    TYPE(ui::PaintData);
    FIELD(ui::PaintData, kind);
    FIELD(ui::PaintData, text);
    FIELD(ui::PaintData, wrap);
    FIELD(ui::PaintData, max_lines);
    FIELD(ui::PaintData, text_align);
    TYPE(ui::paint::PaintRecord);
    TYPE(ui::paint::PaintCache::Entry);
    TYPE(ui::a11y::A11yNode);
    FIELD(ui::a11y::A11yNode, id);
    FIELD(ui::a11y::A11yNode, role);
    FIELD(ui::a11y::A11yNode, name);
    FIELD(ui::a11y::A11yNode, bounds);
    FIELD(ui::a11y::A11yNode, children);
    return 0;
}
