// SPDX-License-Identifier: MIT
//
// TreeChart view (pan, zoom, fit, reveal), keyboard navigation and hit testing (tree_chart.hpp).

#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/ui/chart/tree_chart.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/focus.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tessera::ui::chart {
namespace {

namespace key = tessera::ui::key;

struct Keys {
    KeyCode forward;  // towards the children
    KeyCode back;     // towards the root
    KeyCode previous; // previous sibling
    KeyCode next;
};

Keys keys_for(TreeDirection d) noexcept {
    switch (d) {
    case TreeDirection::TopToBottom:
        return {key::kArrowDown, key::kArrowUp, key::kArrowLeft, key::kArrowRight};
    case TreeDirection::BottomToTop:
        return {key::kArrowUp, key::kArrowDown, key::kArrowLeft, key::kArrowRight};
    case TreeDirection::LeftToRight:
        return {key::kArrowRight, key::kArrowLeft, key::kArrowUp, key::kArrowDown};
    case TreeDirection::RightToLeft:
        return {key::kArrowLeft, key::kArrowRight, key::kArrowUp, key::kArrowDown};
    }
    return {};
}

} // namespace

void TreeChart::apply_view() {
    const int written =
        std::snprintf(transform_text_, sizeof transform_text_,
                      "translate(%.2fpx, %.2fpx) scale(%.4f)", static_cast<double>(view_.tx),
                      static_cast<double>(view_.ty), static_cast<double>(view_.scale));
    if (written <= 0 || static_cast<std::size_t>(written) >= sizeof transform_text_) {
        return;
    }
    content_->set_inline_style(
        ui::style::PropertyId::Transform,
        std::string_view(transform_text_, static_cast<std::size_t>(written)));
}

void TreeChart::set_view(const TreeChartView& view) {
    const float lo = std::max(options_.min_zoom, 1e-4f);
    const float hi = std::max(options_.max_zoom, lo);
    TreeChartView next = view;
    next.scale = std::isfinite(view.scale) ? std::clamp(view.scale, lo, hi) : 1.0f;
    next.tx = std::isfinite(view.tx) ? view.tx : 0.0f;
    next.ty = std::isfinite(view.ty) ? view.ty : 0.0f;
    if (next.tx == view_.tx && next.ty == view_.ty && next.scale == view_.scale) {
        return;
    }
    view_ = next;
    apply_view();
    sync_scene();
}

void TreeChart::pan_by(float dx, float dy) {
    set_view({view_.tx + dx, view_.ty + dy, view_.scale});
}

void TreeChart::zoom_at(float factor, float px, float py) {
    if (!std::isfinite(factor) || factor <= 0.0f) {
        return;
    }
    const float lo = std::max(options_.min_zoom, 1e-4f);
    const float hi = std::max(options_.max_zoom, lo);
    const float s = std::clamp(view_.scale * factor, lo, hi);
    const float k = s / view_.scale;
    set_view({px - (px - view_.tx) * k, py - (py - view_.ty) * k, s});
}

void TreeChart::fit_to_view(float padding) {
    const rendering::rhi::Rect& b = layout_.bounds;
    if (b.width <= 0.0f || b.height <= 0.0f || viewport_w_ <= 0.0f || viewport_h_ <= 0.0f) {
        return;
    }
    const float pad = std::max(0.0f, padding);
    const float fit =
        std::min((viewport_w_ - 2.0f * pad) / b.width, (viewport_h_ - 2.0f * pad) / b.height);
    const float s = std::clamp(fit, std::max(options_.min_zoom, 1e-4f), options_.max_zoom);
    set_view({(viewport_w_ - b.width * s) * 0.5f, (viewport_h_ - b.height * s) * 0.5f, s});
}

void TreeChart::reveal(std::size_t item) {
    if (item >= items_.size() || viewport_w_ <= 0.0f || viewport_h_ <= 0.0f) {
        return;
    }
    const rendering::rhi::Rect& r = layout_.rects[item];
    const float s = view_.scale;
    const auto axis = [](float lo, float hi, float view_size, float offset) {
        const float a = lo + offset;
        const float b = hi + offset;
        if (hi - lo >= view_size || a < 0.0f) {
            return -a; // align the near edge (also when the node is larger than the viewport)
        }
        return b > view_size ? view_size - b : 0.0f;
    };
    const float dx = axis(r.x * s, r.right() * s, viewport_w_, view_.tx);
    const float dy = axis(r.y * s, r.bottom() * s, viewport_h_, view_.ty);
    if (dx != 0.0f || dy != 0.0f) {
        set_view({view_.tx + dx, view_.ty + dy, s});
    }
}

void TreeChart::update_tab_stops(std::size_t previous, std::size_t next) {
    if (Node* p = node_for(previous)) {
        p->set_tab_index(-1);
    }
    if (Node* n = node_for(next)) {
        n->set_tab_index(0);
    }
}

bool TreeChart::move_active(std::size_t item) {
    if (item >= items_.size() || !shown(item)) {
        return false;
    }
    if (item != active_) {
        const std::size_t previous = active_;
        active_ = item;
        update_tab_stops(previous, item);
        if (on_active_changed) {
            on_active_changed(item);
        }
    }
    reveal(item);
    sync_scene();
    if (focus_ != nullptr && realized_[item] != nullptr) {
        focus_->request_focus(realized_[item]);
    }
    return true;
}

bool TreeChart::set_active(std::size_t item) {
    return move_active(item);
}

bool TreeChart::handle_key(KeyCode code) {
    if (items_.empty()) {
        return false;
    }
    const std::size_t at = active_;
    const Keys k = keys_for(options_.direction);
    if (code == k.forward) {
        if (!has_children(at)) {
            return false;
        }
        if (!items_[at].expanded) {
            return set_expanded(at, true);
        }
        return move_active(static_cast<std::size_t>(kids_[first_[at]]));
    }
    if (code == k.back) {
        const std::int32_t parent = items_[at].parent;
        return parent != kTreeNoParent && move_active(static_cast<std::size_t>(parent));
    }
    if (code == k.previous || code == k.next) {
        const std::int32_t parent = items_[at].parent;
        if (parent == kTreeNoParent) {
            return false;
        }
        const auto p = static_cast<std::size_t>(parent);
        const std::size_t count = first_[p + 1] - first_[p];
        const std::size_t pos = sibling_pos_[at];
        const std::size_t to = code == k.next ? pos + 1 : pos;
        if ((code == k.next && to >= count) || (code == k.previous && pos == 0)) {
            return false;
        }
        return move_active(
            static_cast<std::size_t>(kids_[first_[p] + (code == k.next ? to : pos - 1)]));
    }
    if (code == key::kHome) {
        return move_active(layout_.root);
    }
    if (code == key::kEnd) {
        std::size_t v = layout_.root;
        while (has_children(v) && items_[v].expanded) {
            v = static_cast<std::size_t>(kids_[first_[v + 1] - 1]);
        }
        return move_active(v);
    }
    if (code == key::kEnter || code == key::kSpace) {
        return toggle(at);
    }
    return false;
}

std::optional<std::size_t> TreeChart::hit_item(float vx, float vy) const {
    if (view_.scale <= 0.0f) {
        return std::nullopt;
    }
    const float cx = (vx - view_.tx) / view_.scale;
    const float cy = (vy - view_.ty) / view_.scale;
    const auto recs = tween_.records();
    for (std::size_t i = recs.size(); i-- > 0;) {
        const rendering::rhi::Rect& r = recs[i].rect;
        if (recs[i].opacity > 0.5f && cx >= r.x && cx <= r.right() && cy >= r.y &&
            cy <= r.bottom()) {
            return i;
        }
    }
    return std::nullopt;
}

} // namespace tessera::ui::chart
