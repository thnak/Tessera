// SPDX-License-Identifier: MIT
//
// TreeChart: data, layout, tween and scene realization (tree_chart.hpp). View and keyboard
// handling are in tree_chart_input.cpp.

#include "tessera/ui/chart/tree_chart.hpp"
#include "tessera/ui/scene/focus.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace tessera::ui::chart {
namespace {

// Formats into the buffer the node is not viewing and returns it.
template<std::size_t N>
std::string_view put(TreeChartTextSlot<N>& slot, const char* pattern, double a, double b = 0.0,
                     double c = 0.0) {
    slot.current = static_cast<unsigned char>(1 - slot.current);
    char* out = slot.text[slot.current];
    std::snprintf(out, N, pattern, a, b, c);
    return out;
}

bool same(const rendering::rhi::Rect& a, const rendering::rhi::Rect& b) noexcept {
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

} // namespace

struct TreeChartNodeText {
    TreeChartTextSlot<24> left;
    TreeChartTextSlot<24> top;
    TreeChartTextSlot<24> width;
    TreeChartTextSlot<24> height;
    TreeChartTextSlot<16> opacity;
    char level[16]{};
    char posinset[16]{};
    char setsize[16]{};
};

TreeChart::TreeChart(NodeId id_base, TreeChartOptions options, NodeBuilder builder)
    : id_base_(id_base),
      options_(std::move(options)),
      builder_(std::move(builder)),
      tween_(options_.animation) {
    root_ = std::make_unique<Node>(id_base_);
    root_ptr_ = root_.get();
    root_ptr_->set_element_kind("TreeChart");
    root_ptr_->set_role("tree");
    if (!options_.label.empty()) {
        root_ptr_->set_aria("aria-label", options_.label);
    }
    root_ptr_->set_inline_style("position", "relative");
    root_ptr_->set_inline_style("overflow", "hidden");
    auto content = std::make_unique<Node>(id_base_ + 1);
    content->set_element_kind("TreeChartContent");
    content->set_inline_style("position", "absolute");
    content->set_inline_style("left", "0px");
    content->set_inline_style("top", "0px");
    content->set_inline_style("width", "0px");
    content->set_inline_style("height", "0px");
    content->set_inline_style("transform-origin", "0px 0px");
    content_ = &root_ptr_->add_child(std::move(content));
    apply_view();
}

TreeChart::~TreeChart() = default;

bool TreeChart::set_items(std::vector<TreeChartItem> items) {
    std::vector<std::int32_t> parents(items.size());
    std::vector<TreeNodeSize> sizes(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        parents[i] = items[i].parent;
        sizes[i] = {items[i].width, items[i].height};
    }
    const TreeLayoutResult probe = layout_tree(parents, sizes, {}, {});
    if (!probe.ok()) {
        status_ = probe.status;
        return false;
    }
    for (std::size_t i = 0; i < realized_.size(); ++i) {
        if (realized_[i] != nullptr) {
            unrealize(i);
        }
    }
    items_ = std::move(items);
    const std::size_t n = items_.size();
    first_.assign(n + 1, 0);
    for (const TreeChartItem& it : items_) {
        if (it.parent != kTreeNoParent) {
            ++first_[static_cast<std::size_t>(it.parent) + 1];
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        first_[i + 1] += first_[i];
    }
    kids_.assign(first_[n], 0);
    sibling_pos_.assign(n, 0);
    std::vector<std::uint32_t> fill(first_.begin(), first_.end() - 1);
    for (std::size_t i = 0; i < n; ++i) {
        if (items_[i].parent != kTreeNoParent) {
            const auto p = static_cast<std::size_t>(items_[i].parent);
            sibling_pos_[i] = fill[p] - first_[p];
            kids_[fill[p]++] = static_cast<std::int32_t>(i);
        }
    }
    realized_.assign(n, nullptr);
    text_.clear();
    text_.resize(n);
    applied_rect_.assign(n, {});
    applied_opacity_.assign(n, -1.0f);
    realized_count_ = 0;
    active_ = probe.root;
    status_ = TreeLayoutStatus::Ok;
    relayout(false);
    return true;
}

void TreeChart::set_options(TreeChartOptions options) {
    options_ = std::move(options);
    // The label string moved: re-point the borrowed view.
    if (!options_.label.empty()) {
        root_ptr_->set_aria("aria-label", options_.label);
    }
    tween_.set_options(options_.animation);
    if (status_ == TreeLayoutStatus::Ok) {
        relayout(true);
    }
}

void TreeChart::set_viewport(float width, float height) {
    viewport_w_ = std::max(0.0f, width);
    viewport_h_ = std::max(0.0f, height);
    root_ptr_->set_inline_style("width", put(root_width_, "%.2fpx", viewport_w_));
    root_ptr_->set_inline_style("height", put(root_height_, "%.2fpx", viewport_h_));
    sync_scene();
}

Node* TreeChart::node_for(std::size_t item) const noexcept {
    return item < realized_.size() ? realized_[item] : nullptr;
}

bool TreeChart::has_children(std::size_t item) const noexcept {
    return item < items_.size() && first_[item + 1] > first_[item];
}

bool TreeChart::expanded(std::size_t item) const noexcept {
    return item < items_.size() && items_[item].expanded;
}

bool TreeChart::shown(std::size_t item) const noexcept {
    return item < layout_.visible.size() && layout_.visible[item] != 0;
}

bool TreeChart::set_expanded(std::size_t item, bool expanded) {
    if (!has_children(item)) {
        return false;
    }
    if (items_[item].expanded == expanded) {
        return true;
    }
    items_[item].expanded = expanded;
    relayout(true);
    refresh_aria(item);
    if (on_expanded_changed) {
        on_expanded_changed(item, expanded);
    }
    return true;
}

bool TreeChart::toggle(std::size_t item) {
    return has_children(item) && set_expanded(item, !items_[item].expanded);
}

std::size_t TreeChart::nearest_shown(std::size_t item) const noexcept {
    while (item < items_.size() && layout_.visible[item] == 0 &&
           items_[item].parent != kTreeNoParent) {
        item = static_cast<std::size_t>(items_[item].parent);
    }
    return item;
}

void TreeChart::build_records(std::vector<ChartTweenRecord>& out) const {
    out.resize(items_.size());
    for (std::size_t i = 0; i < items_.size(); ++i) {
        ChartTweenRecord r;
        r.key = i;
        r.rect = layout_.rects[i];
        r.opacity = layout_.visible[i] != 0 ? 1.0f : 0.0f;
        out[i] = r;
    }
}

void TreeChart::relayout(bool animate) {
    const std::size_t n = items_.size();
    std::vector<std::int32_t> parents(n);
    std::vector<TreeNodeSize> sizes(n);
    std::vector<std::uint8_t> collapsed(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        parents[i] = items_[i].parent;
        sizes[i] = {items_[i].width, items_[i].height};
        collapsed[i] = (!items_[i].expanded && has_children(i)) ? 1 : 0;
    }
    layout_ = layout_tree(parents, sizes, collapsed,
                          {options_.direction, options_.sibling_gap, options_.level_gap});
    build_records(records_);
    if (animate && tween_.records().size() == n) {
        tween_.update(records_);
    } else {
        tween_.start(records_, ChartInitialDraw::None);
    }
    const std::size_t previous = active_;
    active_ = nearest_shown(active_);
    if (active_ != previous) {
        update_tab_stops(previous, active_);
        for (const Node* p = focus_ != nullptr ? focus_->focused() : nullptr; p != nullptr;
             p = p->parent()) {
            if (p == root_ptr_) {
                realize(active_);
                focus_->request_focus(realized_[active_]);
                break;
            }
        }
        if (on_active_changed) {
            on_active_changed(active_);
        }
    }
    sync_scene();
}

rendering::rhi::Rect TreeChart::current_rect(std::size_t item) const noexcept {
    if (item >= items_.size()) {
        return {};
    }
    const auto recs = tween_.records();
    return item < recs.size() ? recs[item].rect : layout_.rects[item];
}

void TreeChart::sync_scene() {
    const auto recs = tween_.records();
    if (recs.size() != items_.size()) {
        return;
    }
    const float s = view_.scale > 0.0f ? view_.scale : 1.0f;
    const float margin = options_.window_margin;
    const float rx0 = (-view_.tx - margin) / s;
    const float ry0 = (-view_.ty - margin) / s;
    const float rx1 = (viewport_w_ - view_.tx + margin) / s;
    const float ry1 = (viewport_h_ - view_.ty + margin) / s;
    for (std::size_t i = 0; i < recs.size(); ++i) {
        const rendering::rhi::Rect& r = recs[i].rect;
        const float opacity = recs[i].opacity;
        bool want = opacity > 0.001f;
        if (want && options_.windowing) {
            want = r.right() >= rx0 && r.x <= rx1 && r.bottom() >= ry0 && r.y <= ry1;
        }
        want = want || (i == active_ && shown(i));
        if (want) {
            if (realized_[i] == nullptr) {
                realize(i);
            }
            style_wrapper(i, r, opacity);
        } else if (realized_[i] != nullptr) {
            unrealize(i);
        }
    }
}

void TreeChart::realize(std::size_t item) {
    if (realized_[item] != nullptr) {
        return;
    }
    auto wrapper = std::make_unique<Node>(id_base_ + 2 + item);
    wrapper->set_element_kind("TreeChartNode");
    wrapper->set_role("treeitem");
    wrapper->set_focusable(true);
    wrapper->set_tab_index(item == active_ ? 0 : -1);
    wrapper->set_inline_style("position", "absolute");
    if (builder_) {
        if (std::unique_ptr<Node> body = builder_(item)) {
            wrapper->add_child(std::move(body));
        }
    }
    realized_[item] = &content_->add_child(std::move(wrapper));
    text_[item] = std::make_unique<TreeChartNodeText>();
    applied_opacity_[item] = -1.0f;
    ++realized_count_;
    refresh_aria(item);
}

void TreeChart::unrealize(std::size_t item) {
    Node* node = realized_[item];
    if (node == nullptr) {
        return;
    }
    // A removed subtree must not hold the keyboard focus.
    for (const Node* p = focus_ != nullptr ? focus_->focused() : nullptr; p != nullptr;
         p = p->parent()) {
        if (p == node) {
            focus_->clear_focus();
            break;
        }
    }
    (void)content_->remove_child(*node);
    realized_[item] = nullptr;
    text_[item].reset();
    --realized_count_;
}

void TreeChart::style_wrapper(std::size_t item, const rendering::rhi::Rect& rect, float opacity) {
    Node& node = *realized_[item];
    if (applied_opacity_[item] < 0.0f || !same(applied_rect_[item], rect)) {
        TreeChartNodeText& t = *text_[item];
        node.set_inline_style("left", put(t.left, "%.2fpx", rect.x));
        node.set_inline_style("top", put(t.top, "%.2fpx", rect.y));
        node.set_inline_style("width", put(t.width, "%.2fpx", rect.width));
        node.set_inline_style("height", put(t.height, "%.2fpx", rect.height));
        applied_rect_[item] = rect;
    }
    if (applied_opacity_[item] != opacity) {
        node.set_inline_style("opacity", put(text_[item]->opacity, "%.3f", opacity));
        applied_opacity_[item] = opacity;
    }
}

void TreeChart::refresh_aria(std::size_t item) {
    Node* node = node_for(item);
    if (node == nullptr) {
        return;
    }
    TreeChartNodeText& t = *text_[item];
    std::snprintf(t.level, sizeof t.level, "%u", layout_.level[item] + 1);
    node->set_aria("aria-level", t.level);
    const std::int32_t parent = items_[item].parent;
    const std::size_t siblings = parent == kTreeNoParent
                                     ? 1
                                     : first_[static_cast<std::size_t>(parent) + 1] -
                                           first_[static_cast<std::size_t>(parent)];
    std::snprintf(t.posinset, sizeof t.posinset, "%u", sibling_pos_[item] + 1);
    std::snprintf(t.setsize, sizeof t.setsize, "%zu", siblings);
    node->set_aria("aria-posinset", t.posinset);
    node->set_aria("aria-setsize", t.setsize);
    if (!items_[item].label.empty()) {
        node->set_aria("aria-label", items_[item].label);
    }
    if (has_children(item)) {
        node->set_aria("aria-expanded", items_[item].expanded ? "true" : "false");
    }
}

bool TreeChart::tick(double dt_ms) {
    if (!tween_.is_active()) {
        return false;
    }
    const bool changed = tween_.advance(dt_ms);
    if (changed) {
        sync_scene();
    }
    return changed;
}

rendering::path::Path TreeChart::edge_path(std::size_t item) const {
    if (item >= items_.size() || items_[item].parent == kTreeNoParent || !shown(item)) {
        return {};
    }
    const rendering::rhi::Rect parent = current_rect(static_cast<std::size_t>(items_[item].parent));
    const rendering::rhi::Rect child = current_rect(item);
    TreeEdgeOptions edge;
    edge.style = options_.edge_style;
    edge.direction = options_.direction;
    const auto [a, b] = tree_edge_anchors(parent, child, options_.direction);
    const float span = std::max(std::fabs(b.x - a.x), std::fabs(b.y - a.y));
    const bool horizontal = options_.direction == TreeDirection::LeftToRight ||
                            options_.direction == TreeDirection::RightToLeft;
    const float depth = horizontal ? std::fabs(b.x - a.x) : std::fabs(b.y - a.y);
    edge.bus_ratio =
        (depth > 0.0f && span > 0.0f) ? std::min(1.0f, options_.level_gap * 0.5f / depth) : 0.5f;
    return route_tree_edge(parent, child, edge);
}

} // namespace tessera::ui::chart
