// SPDX-License-Identifier: MIT

#include "tessera/ui/overlay/overlay_binding.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <utility>

namespace tessera::ui {

// Shared with the entry's callbacks so a dismissal after the binding is gone cannot dangle.
struct OverlayBinding::State {
    OverlayHandle handle;
    std::function<void(Node&)> content;
    std::function<void(OverlayDismissReason)> on_dismiss;
    std::function<void(Node&)> unmount;
};

void OverlayBinding::set_first_focusable_id(NodeId node) {
    base_.first_focusable_id = node;
    if (state_->handle && node != 0) {
        host_.set_first_focusable_id(state_->handle, node);
    }
}

OverlayBinding::OverlayBinding(OverlayHost& host, OverlaySpec base)
    : host_(host),
      base_(std::move(base)),
      state_(std::make_shared<State>()) {}

OverlayBinding::~OverlayBinding() {
    if (state_->handle) {
        host_.close(state_->handle);
    }
    state_->handle = {};
    state_->on_dismiss = nullptr;
    state_->unmount = nullptr;
}

OverlaySide overlay_side_from_token(std::string_view token, OverlaySide fallback) {
    if (token == "top") {
        return OverlaySide::Top;
    }
    if (token == "bottom") {
        return OverlaySide::Bottom;
    }
    if (token == "start") {
        return OverlaySide::Start;
    }
    if (token == "end") {
        return OverlaySide::End;
    }
    if (token == "center") {
        return OverlaySide::Center;
    }
    return fallback;
}

OverlayAlign overlay_align_from_token(std::string_view token, OverlayAlign fallback) {
    if (token == "start") {
        return OverlayAlign::Start;
    }
    if (token == "center") {
        return OverlayAlign::Center;
    }
    if (token == "end") {
        return OverlayAlign::End;
    }
    return fallback;
}

void OverlayBinding::set_side(OverlaySide side) {
    if (!base_.placement) {
        base_.placement = OverlayPlacement{};
    }
    base_.placement->side = side;
}

void OverlayBinding::set_align(OverlayAlign align) {
    if (!base_.placement) {
        base_.placement = OverlayPlacement{};
    }
    base_.placement->align = align;
}

void OverlayBinding::set_anchor_point(float x, float y) {
    // A non-finite coordinate counts as 0, the rule placement applies in `compute_placement`; the
    // rect anchor is a zero-size point, so side/align/gap place the box against it as against a
    // node.
    anchor_point_ = std::pair{std::isfinite(x) ? x : 0.0f, std::isfinite(y) ? y : 0.0f};
    anchor_ = 0;
    anchor_id_.clear();
}

void OverlayBinding::set_anchor_id(std::string_view id) {
    anchor_id_.assign(id);
    if (!anchor_id_.empty()) {
        anchor_ = 0;
        anchor_point_.reset();
    }
}

void OverlayBinding::set_gap(float gap) {
    if (!base_.placement) {
        base_.placement = OverlayPlacement{};
    }
    base_.placement->gap = gap < 0.0f ? 0.0f : gap;
}

void OverlayBinding::set_content(std::function<void(Node&)> content) {
    state_->content = std::move(content);
}

void OverlayBinding::set_unmount(std::function<void(Node&)> callback) {
    state_->unmount = std::move(callback);
}

void OverlayBinding::set_on_dismiss(std::function<void(OverlayDismissReason)> callback) {
    state_->on_dismiss = std::move(callback);
}

void OverlayBinding::update(bool open) {
    if (!open) {
        // A close edge forgets a remembered descent: it asked for focus inside a popup that is
        // not opening, and carrying it to the next open would yank focus months later.
        focus_first_pending_ = false;
    }
    if (open == requested_) {
        if (open && state_->handle && anchor_id_ != applied_anchor_id_) {
            applied_anchor_id_ = anchor_id_;
            host_.set_anchor_id(state_->handle, anchor_id_);
        }
        return;
    }
    requested_ = open;
    if (!open) {
        if (state_->handle) {
            host_.close(state_->handle);
            state_->handle = {};
        }
        applied_anchor_id_.clear();
        return;
    }
    if (state_->handle) {
        if (anchor_id_ != applied_anchor_id_) {
            applied_anchor_id_ = anchor_id_;
            host_.set_anchor_id(state_->handle, anchor_id_);
        }
        return;
    }
    OverlaySpec spec = base_;
    if (anchor_point_) {
        // The point anchor (#1327) wins over the node and stable-id anchors: the same precedence
        // the setters keep (writing one clears the others), restated here so a base placement's own
        // anchor cannot outrank it either.
        OverlayPlacement placement = spec.placement.value_or(OverlayPlacement{});
        placement.anchor = OverlayAnchor::at(
            rendering::rhi::Rect{anchor_point_->first, anchor_point_->second, 0.0f, 0.0f});
        spec.placement = placement;
        spec.anchor_id.clear();
    } else if (!anchor_id_.empty()) {
        spec.anchor_id = anchor_id_;
    } else if (anchor_ != 0) {
        OverlayPlacement placement = spec.placement.value_or(OverlayPlacement{});
        placement.anchor = OverlayAnchor::of(anchor_);
        spec.placement = placement;
        spec.anchor_id.clear();
    }
    const std::shared_ptr<State> state = state_;
    spec.mount = [state](Node& content) {
        if (state->content) {
            state->content(content);
        }
    };
    spec.unmount = [state](Node& content) {
        if (state->unmount) {
            state->unmount(content);
        }
    };
    spec.on_dismiss = [state](OverlayHandle handle, OverlayDismissReason reason) {
        if (state->handle != handle) {
            return;
        }
        state->handle = {};
        if (state->on_dismiss) {
            state->on_dismiss(reason);
        }
    };
    state_->handle = host_.open(std::move(spec));
    applied_anchor_id_ = anchor_id_;
    if (focus_first_pending_) {
        // The handler asked before this edge existed (see focus_first): the entry is pending
        // until the host flushes it, so the request goes pending on the entry for apply_focus.
        focus_first_pending_ = false;
        host_.request_first_focus(state_->handle);
    }
}

bool OverlayBinding::focus_first(FocusManager* focus_manager) {
    if (focus_manager == nullptr || base_.focus != OverlayFocus::First) {
        return false;
    }
    if (!state_->handle) {
        // No entry yet: the handler runs ahead of the apply_state whose update() carries the
        // open edge (set_open(true); focusFirst(); apply_state();), so remember the descent
        // for that edge instead of dropping it. A following update(false) forgets it again.
        focus_first_pending_ = true;
        return false;
    }
    // The handle exists, but the handler still runs ahead of the apply_state that carries its
    // change (a swap inside the open entry): an immediate descent would read the old subtree.
    // Keep the request pending on the entry and let the host's per-frame `apply_focus` resolve
    // it after layout, when the new content is in the tree; the `update` that follows this
    // handler retargets the live entry's scope before that drain. The direct
    // `OverlayHost::focus_first` stays for callers outside a state handler.
    host_.request_first_focus(state_->handle);
    return false;
}

bool OverlayBinding::is_open() const {
    return state_->handle && host_.is_open(state_->handle);
}

OverlayHandle OverlayBinding::handle() const {
    return state_->handle;
}

} // namespace tessera::ui
