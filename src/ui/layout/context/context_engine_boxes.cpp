// SPDX-License-Identifier: MIT
//
// Box emission for `ContextEngine`: the pre-order walk that turns the retained `LayoutTree` into
// the caller's `LayoutResult`, with the table's own order and wrapper box (table-layout.md section
// 5), the text-fit fact, and the incremental diff that lists the boxes a consumer must rewrite.
// The incremental patch (`patch_boxes`, ADR-143 section 13.1) rewrites only the boxes a pass
// touched and keeps every clean subtree whose absolute bounds did not move.
// Split from `context_engine.cpp` to keep each file to one responsibility.

#include "context/context_engine_boxes.hpp"
#include "context/context_engine_internal.hpp"
#include "context/table_context.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace tessera::ui::layout::ctx {

namespace {

// The padding paint draws inside: a px value as authored, and for any other unit or a math
// function what layout applied on that side (`applied`, the inset less the border), as paint's
// `used_padding` reads it.
float paint_padding_px(const style::ComputedStyle& style, style::PropertyRef name, float applied) {
    const auto typed = style.effective_typed(name.id);
    if (!typed) {
        return 0.0f;
    }
    if (typed->tag == style::ValueTag::Length && typed->unit == style::Unit::Px) {
        return typed->as_float() >= 0.0f ? typed->as_float() : 0.0f;
    }
    if (typed->tag == style::ValueTag::Number) {
        return typed->as_float() >= 0.0f ? typed->as_float() : 0.0f;
    }
    if (typed->tag == style::ValueTag::Percent || typed->tag == style::ValueTag::Length ||
        typed->tag == style::ValueTag::Ref || typed->tag == style::ValueTag::InlineRef) {
        return std::max(0.0f, applied);
    }
    return 0.0f;
}

// The style facts `apply_layout` reads from a box.
void write_overflow_facts(const LayoutNode& node, LayoutBox& box) noexcept {
    box.clips = node.style.overflow != Overflow::Visible;
    box.out_of_flow = node.style.position == Position::Absolute;
    box.scroll_container = node.style.scroll_container;
}

} // namespace

TextFit measure_text_fit(const LayoutNode& node, const LayoutInput& input, const rhi::Rect& bounds,
                         text::TextMeasureCache& cache) {
    if (node.text.empty() || node.kind == ContextKind::Hidden) {
        return TextFit::Unknown;
    }
    const float pad_left = paint_padding_px(input.style, "padding-left",
                                            node.layout.inset_left - node.resolved_border[0]);
    const float pad_top = paint_padding_px(input.style, "padding-top",
                                           node.layout.inset_top - node.resolved_border[1]);
    const float pad_right = paint_padding_px(input.style, "padding-right",
                                             node.layout.inset_right - node.resolved_border[2]);
    const float pad_bottom = paint_padding_px(input.style, "padding-bottom",
                                              node.layout.inset_bottom - node.resolved_border[3]);
    const float content_width = std::max(0.0f, bounds.width - pad_left - pad_right);
    const float content_height = std::max(0.0f, bounds.height - pad_top - pad_bottom);
    if (content_width <= 0.0f || content_height <= 0.0f) {
        return TextFit::Unknown;
    }
    const text::TextStyle& text_style = node.text_style;
    text::TextConstraints constraints;
    constraints.max_width = content_width;
    constraints.wrap = node.text_wrap && text::white_space_wraps(text_style.white_space);
    const text::TextMetrics metrics = cache.measure(node.text, text_style, constraints);
    if (metrics.width > content_width || metrics.height > content_height) {
        return TextFit::Overflows;
    }
    if (text_style.line_height > 0.0f) {
        text::TextStyle natural = text_style;
        natural.line_height = 0.0f;
        const text::TextMetrics natural_metrics = cache.measure(node.text, natural, constraints);
        const float natural_line =
            natural_metrics.line_count > 0
                ? natural_metrics.height / static_cast<float>(natural_metrics.line_count)
                : 0.0f;
        constexpr float kLineHeightDeficit = 0.5f;
        if (text_style.line_height < natural_line - kLineHeightDeficit) {
            return TextFit::Unknown;
        }
    }
    return TextFit::Fits;
}

namespace {

// Emits `node`'s box and then its descendants' in the order a consumer applies them (CSS `order`
// within each parent, ties keeping source order), and records each box's subtree box count
// (`subtree[i]`, box `i` included) parallel to `out`. The caller pre-clears both lists, so a
// steady frame reuses their storage.
//
// A table is the one exception to pre-order: `table-layout.md` section 5 orders its boxes
// captions, groups, rows, cells, hidden, the order the old table engine emitted, and the table
// node's box is the bordered table between the captions (`shrink_to_table_box`).
float caption_height(const LayoutNode& node, bool bottom) noexcept {
    const bool is_bottom = (node.table_flags & table_flags::kCaptionBottom) != 0;
    return is_bottom == bottom ? node.layout.size.height : 0.0f;
}

// The origin of `node`'s parent, relative to `table`'s wrapper origin, summing the positions of
// the chain of table-part ancestors (a cell inside a row, a row inside a group). The node's own
// position is added by the caller (the recursive walk adds it, as it does for every child).
Point offset_from_table(const LayoutNode& node, const LayoutNode& table) noexcept {
    Point offset;
    for (const LayoutNode* walk = node.parent; walk != nullptr && walk != &table;
         walk = walk->parent) {
        offset.x += walk->layout.position.x;
        offset.y += walk->layout.position.y;
    }
    return offset;
}

void gather_inputs(const LayoutInput& input,
                   std::vector<std::pair<std::uint64_t, const LayoutInput*>>& out) {
    out.emplace_back(input.id, &input);
    for (const LayoutInput& child : input.children) {
        gather_inputs(child, out);
    }
}

// Appends one box for `node` (no descendants), for a structural table part.
void emit_own_box(LayoutNode& node, const LayoutInput& input, float x, float y,
                  text::TextMeasureCache& cache, bool recompute_fits, std::vector<LayoutBox>& out,
                  std::vector<std::uint32_t>& subtree) {
    LayoutBox box{input.id, rhi::Rect{x, y, node.layout.size.width, node.layout.size.height},
                  LayoutInsets{node.layout.inset_left, node.layout.inset_top,
                               node.layout.inset_right, node.layout.inset_bottom}};
    if (node.text_fit_valid() && !recompute_fits) {
        box.text_fit = node.text_fit();
    } else {
        box.text_fit = measure_text_fit(node, input, box.bounds, cache);
        node.set_text_fit(box.text_fit);
    }
    write_overflow_facts(node, box);
    out.push_back(box);
    subtree.push_back(1);
    node.set_box_dirty(false);
}

// The table's own emission order, recorded on the table node by the table context
// (`node.items`): captions, groups, rows, cells, structural columns, hidden subtrees. A group,
// row or column emits its own box; a caption, cell or hidden subtree carries its descendants.
void collect_table_children(LayoutNode& table, const LayoutInput& input, float x, float y,
                            text::TextMeasureCache& cache, bool recompute_fits,
                            std::vector<LayoutBox>& out, std::vector<std::uint32_t>& subtree) {
    std::vector<std::pair<std::uint64_t, const LayoutInput*>> inputs;
    gather_inputs(input, inputs);
    std::sort(inputs.begin(), inputs.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    const auto find_input = [&inputs](std::uint64_t id) -> const LayoutInput* {
        const auto it =
            std::lower_bound(inputs.begin(), inputs.end(), id,
                             [](const std::pair<std::uint64_t, const LayoutInput*>& entry,
                                std::uint64_t value) { return entry.first < value; });
        return it != inputs.end() && it->first == id ? it->second : nullptr;
    };
    const auto own_only = [](TablePart part) {
        switch (part) {
        case TablePart::RowGroup:
        case TablePart::HeaderGroup:
        case TablePart::FooterGroup:
        case TablePart::Row:
        case TablePart::ColumnGroup:
        case TablePart::Column:
            return true;
        default:
            return false;
        }
    };
    for (LayoutNode* const part : table.items) {
        const LayoutInput* const part_input = find_input(part->id);
        if (part_input == nullptr) {
            continue;
        }
        const Point offset = offset_from_table(*part, table);
        if (own_only(part->table_part)) {
            emit_own_box(*part, *part_input, x + offset.x + part->layout.position.x,
                         y + offset.y + part->layout.position.y, cache, recompute_fits, out,
                         subtree);
        } else {
            collect_boxes(*part, *part_input, x + offset.x, y + offset.y, cache, recompute_fits,
                          out, subtree);
        }
    }
}

} // namespace

void collect_boxes(LayoutNode& node, const LayoutInput& input, float parent_x, float parent_y,
                   text::TextMeasureCache& cache, bool recompute_fits, std::vector<LayoutBox>& out,
                   std::vector<std::uint32_t>& subtree) {
    float x = parent_x + node.layout.position.x;
    float y = parent_y + node.layout.position.y;
    float width = node.layout.size.width;
    float height = node.layout.size.height;
    if (node.kind == ContextKind::Table) {
        float top = 0.0f;
        float bottom = 0.0f;
        for (const LayoutNode* const child : node.children) {
            if (child->table_part == TablePart::Caption) {
                top += caption_height(*child, false);
                bottom += caption_height(*child, true);
            }
        }
        // The node's box is the bordered table between its captions (table-layout.md section 5).
        y += top;
        height = std::max(0.0f, height - top - bottom);
    }
    LayoutBox box{input.id, rhi::Rect{x, y, width, height},
                  LayoutInsets{node.layout.inset_left, node.layout.inset_top,
                               node.layout.inset_right, node.layout.inset_bottom}};
    if (node.text_fit_valid() && !recompute_fits) {
        box.text_fit = node.text_fit();
    } else {
        box.text_fit = measure_text_fit(node, input, box.bounds, cache);
        node.set_text_fit(box.text_fit);
    }
    write_overflow_facts(node, box);
    const std::size_t index = out.size();
    out.push_back(box);
    subtree.push_back(1);
    node.set_box_dirty(false);
    if (node.kind == ContextKind::Table) {
        collect_table_children(node, input, parent_x + node.layout.position.x,
                               parent_y + node.layout.position.y, cache, recompute_fits, out,
                               subtree);
        subtree[index] = static_cast<std::uint32_t>(out.size() - index);
        return;
    }
    if (node.children.size() == input.children.size()) {
        // The common case: no child declares `order`, so source order already is paint order and
        // the per-container scratch vector the sorted path needs is not allocated.
        bool ordered = false;
        for (const LayoutNode* const child : node.children) {
            if (child->style.order != 0) {
                ordered = true;
                break;
            }
        }
        if (!ordered) {
            for (std::size_t i = 0; i < node.children.size(); ++i) {
                collect_boxes(*node.children[i], input.children[i], x, y, cache, recompute_fits,
                              out, subtree);
            }
        } else {
            std::vector<std::size_t> order(node.children.size());
            for (std::size_t i = 0; i < order.size(); ++i) {
                order[i] = i;
            }
            for (std::size_t i = 1; i < order.size(); ++i) {
                const std::size_t key = order[i];
                const int key_order = node.children[key]->style.order;
                std::size_t j = i;
                while (j > 0 && node.children[order[j - 1]]->style.order > key_order) {
                    order[j] = order[j - 1];
                    --j;
                }
                order[j] = key;
            }
            for (const std::size_t child_index : order) {
                collect_boxes(*node.children[child_index], input.children[child_index], x, y, cache,
                              recompute_fits, out, subtree);
            }
        }
    }
    subtree[index] = static_cast<std::uint32_t>(out.size() - index);
}

namespace {

bool same_box(const LayoutBox& a, const LayoutBox& b) noexcept {
    return a.id == b.id && a.bounds.x == b.bounds.x && a.bounds.y == b.bounds.y &&
           a.bounds.width == b.bounds.width && a.bounds.height == b.bounds.height &&
           a.content_insets == b.content_insets && a.text_fit == b.text_fit && a.clips == b.clips &&
           a.out_of_flow == b.out_of_flow && a.scroll_container == b.scroll_container;
}

// True when a node's box can be left exactly as the previous pass emitted it: nothing below it
// was laid out (`box_dirty` is clear), its absolute bounds did not move and its text-fit fact is
// still valid. `x`, `y`, `width` and `height` are the box it would emit now.
bool can_keep_box(const LayoutNode& node, const LayoutBox& old, float x, float y, float width,
                  float height) noexcept {
    return !node.box_dirty() && node.text_fit_valid() && old.bounds.x == x && old.bounds.y == y &&
           old.bounds.width == width && old.bounds.height == height &&
           old.content_insets.left == node.layout.inset_left &&
           old.content_insets.top == node.layout.inset_top &&
           old.content_insets.right == node.layout.inset_right &&
           old.content_insets.bottom == node.layout.inset_bottom &&
           old.clips == (node.style.overflow != Overflow::Visible) &&
           old.out_of_flow == (node.style.position == Position::Absolute) &&
           old.scroll_container == node.style.scroll_container;
}

// Rewrites `node`'s box at the walk's running `index` and, only when it is dirty or moved,
// descends. A clean subtree advances `index` by its recorded box count without a visit. Returns
// false when the previous result cannot answer for this node (an index that no longer names it, a
// child list the input does not match, a laid-out table whose emission order is the full walk's,
// or a box count that no longer adds up): the caller then rebuilds.
bool patch_node(LayoutNode& node, const LayoutInput& input, float parent_x, float parent_y,
                text::TextMeasureCache& cache, std::vector<LayoutBox>& boxes,
                const std::vector<std::uint32_t>& subtree, std::vector<std::uint32_t>& changed,
                std::size_t& index) {
    const std::size_t at = index;
    if (at >= boxes.size() || at >= subtree.size() || subtree[at] == 0 || boxes[at].id != node.id) {
        return false;
    }
    float x = parent_x + node.layout.position.x;
    float y = parent_y + node.layout.position.y;
    float width = node.layout.size.width;
    float height = node.layout.size.height;
    if (node.kind == ContextKind::Table) {
        float top = 0.0f;
        float bottom = 0.0f;
        for (const LayoutNode* const child : node.children) {
            if (child->table_part == TablePart::Caption) {
                top += caption_height(*child, false);
                bottom += caption_height(*child, true);
            }
        }
        y += top;
        height = std::max(0.0f, height - top - bottom);
    }
    if (can_keep_box(node, boxes[at], x, y, width, height)) {
        index = at + subtree[at];
        return index <= boxes.size(); // the whole clean subtree keeps its boxes
    }
    // A laid-out table re-emits its captions, groups, rows, cells and columns in the table
    // context's own order (and its own box is caption-shrunk): the full walk owns that order.
    if (node.kind == ContextKind::Table) {
        return false;
    }
    const LayoutBox old = boxes[at];
    LayoutBox fresh{input.id, rhi::Rect{x, y, width, height},
                    LayoutInsets{node.layout.inset_left, node.layout.inset_top,
                                 node.layout.inset_right, node.layout.inset_bottom}};
    if (node.text_fit_valid()) {
        fresh.text_fit = node.text_fit();
    } else {
        fresh.text_fit = measure_text_fit(node, input, fresh.bounds, cache);
        node.set_text_fit(fresh.text_fit);
    }
    write_overflow_facts(node, fresh);
    if (!same_box(old, fresh)) {
        changed.push_back(static_cast<std::uint32_t>(at));
    }
    boxes[at] = fresh;
    node.set_box_dirty(false);
    if (node.children.size() != input.children.size()) {
        return false;
    }
    index = at + 1;
    bool ordered = false;
    for (const LayoutNode* const child : node.children) {
        if (child->style.order != 0) {
            ordered = true;
            break;
        }
    }
    if (!ordered) {
        for (std::size_t i = 0; i < node.children.size(); ++i) {
            if (!patch_node(*node.children[i], input.children[i], x, y, cache, boxes, subtree,
                            changed, index)) {
                return false;
            }
        }
    } else {
        std::vector<std::size_t> order(node.children.size());
        for (std::size_t i = 0; i < order.size(); ++i) {
            order[i] = i;
        }
        for (std::size_t i = 1; i < order.size(); ++i) {
            const std::size_t key = order[i];
            const int key_order = node.children[key]->style.order;
            std::size_t j = i;
            while (j > 0 && node.children[order[j - 1]]->style.order > key_order) {
                order[j] = order[j - 1];
                --j;
            }
            order[j] = key;
        }
        for (const std::size_t child_index : order) {
            if (!patch_node(*node.children[child_index], input.children[child_index], x, y, cache,
                            boxes, subtree, changed, index)) {
                return false;
            }
        }
    }
    return index == at + subtree[at];
}

// Lists the fresh boxes that differ from the previous result when the box list changed shape (a
// node inserted, removed or reordered): boxes are matched by id, so an insertion does not make
// every box after it look changed. A fresh id is a box the scene has never been written, which the
// apply must write. `order` is scratch: the old list sorted by id, reused between passes.
void diff_boxes_by_id(const std::vector<LayoutBox>& old_boxes, const std::vector<LayoutBox>& fresh,
                      std::vector<std::uint32_t>& changed,
                      std::vector<std::pair<std::uint64_t, std::uint32_t>>& order) {
    order.clear();
    // Headroom and geometric growth: an exact reserve reallocated the whole list whenever a
    // structural pass saw a few more boxes than the last one (an insert frame, then its remove).
    if (order.capacity() < old_boxes.size()) {
        order.reserve(std::max(old_boxes.size() + old_boxes.size() / 4, order.capacity() * 2));
    }
    for (std::size_t i = 0; i < old_boxes.size(); ++i) {
        order.emplace_back(old_boxes[i].id, static_cast<std::uint32_t>(i));
    }
    std::sort(order.begin(), order.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    changed.clear();
    for (std::size_t i = 0; i < fresh.size(); ++i) {
        const auto found =
            std::lower_bound(order.begin(), order.end(), fresh[i].id,
                             [](const auto& entry, std::uint64_t id) { return entry.first < id; });
        if (found == order.end() || found->first != fresh[i].id ||
            !same_box(old_boxes[found->second], fresh[i])) {
            changed.push_back(static_cast<std::uint32_t>(i));
        }
    }
}

} // namespace

bool patch_boxes(LayoutNode& root, const LayoutInput& input, float parent_x, float parent_y,
                 text::TextMeasureCache& cache, std::vector<LayoutBox>& boxes,
                 const std::vector<std::uint32_t>& subtree, std::vector<std::uint32_t>& changed) {
    std::size_t index = 0;
    return patch_node(root, input, parent_x, parent_y, cache, boxes, subtree, changed, index) &&
           index == boxes.size();
}

void diff_boxes(const std::vector<LayoutBox>& old_boxes, const std::vector<LayoutBox>& fresh,
                std::vector<std::uint32_t>& changed,
                std::vector<std::pair<std::uint64_t, std::uint32_t>>& order) {
    changed.clear();
    bool same_order = old_boxes.size() == fresh.size();
    for (std::size_t i = 0; same_order && i < fresh.size(); ++i) {
        same_order = old_boxes[i].id == fresh[i].id;
    }
    if (same_order) {
        // A value change only: the positional compare is allocation-free and one pass.
        for (std::size_t i = 0; i < fresh.size(); ++i) {
            if (!same_box(old_boxes[i], fresh[i])) {
                changed.push_back(static_cast<std::uint32_t>(i));
            }
        }
        return;
    }
    diff_boxes_by_id(old_boxes, fresh, changed, order);
}

} // namespace tessera::ui::layout::ctx
