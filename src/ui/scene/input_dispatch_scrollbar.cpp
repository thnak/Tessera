// SPDX-License-Identifier: MIT
//
// The pointer half of the overlay scrollbar (docs/specs/interaction-defaults-v1.md section 7.4):
// hover shows the thumb and pins it while the pointer is over the track, a press on the thumb drags
// it (the pointer is captured so the drag survives leaving the container), and a press on the track
// moves one page. Mouse and pen only: a touch contact scrolls by dragging the content.

#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scrollbar.hpp"

#include <algorithm>

namespace tessera::ui {
namespace {

bool contains(const rhi::Rect& rect, float x, float y) {
    return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

// The pointer in the container's border-box space (the space scrollbar_geometry answers in).
struct Local {
    float x = 0.0f;
    float y = 0.0f;
};

Local to_local(const Node& container, const InputEvent& input) {
    const rhi::Rect box = container.world_bounds();
    return {input.x - box.x, input.y - box.y};
}

struct Hit {
    ScrollbarAxis axis = ScrollbarAxis::Vertical;
    ScrollbarGeometry geometry;
    bool on_thumb = false;
};

// Which track (and whether its thumb) the pointer is over; nullopt when over neither. A hidden
// thumb has no hit target, so content under an idle scroller keeps its clicks.
std::optional<Hit> hit_track(const Node& container, const InputEvent& input) {
    if (!(container.scrollbar_alpha() > 0.0f)) {
        return std::nullopt;
    }
    const Local at = to_local(container, input);
    for (const ScrollbarAxis axis : {ScrollbarAxis::Vertical, ScrollbarAxis::Horizontal}) {
        const auto geometry = scrollbar_geometry(container, axis);
        if (geometry.has_value() && contains(geometry->track_hit, at.x, at.y)) {
            return Hit{axis, *geometry, contains(geometry->thumb, at.x, at.y)};
        }
    }
    return std::nullopt;
}

} // namespace

void InputRouter::release_scrollbar_hover(Node& root) {
    if (scrollbar_hover_id_ == 0) {
        return;
    }
    if (Node* const previous = scroll_target_for_id(root, scrollbar_hover_id_)) {
        hold_scrollbar(*previous, false);
    }
    scrollbar_hover_id_ = 0;
    scrollbar_hover_pinned_ = false;
}

bool InputRouter::dispatch_scrollbar_pointer(Node& root, const InputEvent& input) {
    if (input.pointer_kind == PointerKind::Touch) {
        return false;
    }
    const bool dragging = scrollbar_drag_.node_id != 0;

    // A drag in flight owns its pointer until that pointer lifts or is cancelled.
    if (dragging && input.pointer_id == scrollbar_drag_.pointer_id) {
        Node* const container = scroll_target_for_id(root, scrollbar_drag_.node_id);
        if (input.type == InputEventType::PointerMove && container != nullptr) {
            const auto geometry = scrollbar_geometry(*container, scrollbar_drag_.axis);
            if (geometry.has_value()) {
                const bool vertical = scrollbar_drag_.axis == ScrollbarAxis::Vertical;
                const Local at = to_local(*container, input);
                const float start =
                    vertical ? container->scrollport_top() : container->scrollport_left();
                const float length = vertical ? geometry->thumb.height : geometry->thumb.width;
                const float viewport =
                    vertical ? scrollport_height(*container) : scrollport_width(*container);
                const float travel = viewport - length;
                const float along = (vertical ? at.y : at.x) - scrollbar_drag_.grab - start;
                const float max = vertical ? max_scroll_y(*container) : max_scroll_x(*container);
                const float offset =
                    travel > 0.0f ? std::clamp(along / travel, 0.0f, 1.0f) * max : 0.0f;
                container->clear_scroll_animation();
                (void)scroll_to(*container, vertical ? container->scroll_x() : offset,
                                vertical ? offset : container->scroll_y());
            }
            return true;
        }
        if (input.type == InputEventType::PointerUp ||
            input.type == InputEventType::PointerCancel || container == nullptr) {
            if (container != nullptr) {
                hold_scrollbar(*container, false);
            }
            scrollbar_drag_ = ScrollbarDrag{};
            remove_capture(input.pointer_id);
            promote_primary_after(input.pointer_id);
            return true;
        }
        return true;
    }

    if (input.type == InputEventType::PointerMove) {
        // Hover: the innermost scroll container under the pointer shows its thumb, and pins it
        // while the pointer is over the track so it does not fade under the cursor.
        Node* const hit = dragging ? nullptr : root.hit_test_deep(input.x, input.y);
        Node* const container = hit == nullptr ? nullptr : scroll_target(*hit);
        if (container == nullptr || !has_scrollbar(*container)) {
            release_scrollbar_hover(root);
            return false;
        }
        if (container->id() != scrollbar_hover_id_) {
            release_scrollbar_hover(root);
            scrollbar_hover_id_ = container->id();
        }
        const bool pinned = hit_track(*container, input).has_value();
        if (pinned != scrollbar_hover_pinned_) {
            scrollbar_hover_pinned_ = pinned;
            hold_scrollbar(*container, pinned);
        } else if (!pinned) {
            reveal_scrollbar(*container);
        }
        return false; // hover never consumes a move
    }

    if (input.type == InputEventType::PointerDown && !dragging &&
        input.button == PointerButton::Left) {
        Node* const hit = root.hit_test_deep(input.x, input.y);
        Node* const container = hit == nullptr ? nullptr : scroll_target(*hit);
        if (container == nullptr) {
            return false;
        }
        const auto track = hit_track(*container, input);
        if (!track.has_value()) {
            return false;
        }
        const bool vertical = track->axis == ScrollbarAxis::Vertical;
        const Local at = to_local(*container, input);
        if (track->on_thumb) {
            if (capture_count_ == 0) {
                primary_pointer_id_ = input.pointer_id;
            }
            scrollbar_drag_ = {container->id(), input.pointer_id, track->axis,
                               (vertical ? at.y : at.x) -
                                   (vertical ? track->geometry.thumb.y : track->geometry.thumb.x)};
            (void)set_pointer_capture(container, input.pointer_id);
            hold_scrollbar(*container, true);
            return true;
        }
        const float lead = vertical ? track->geometry.thumb.y : track->geometry.thumb.x;
        const float point = vertical ? at.y : at.x;
        (void)scroll_scrollbar_page(*container, track->axis, point < lead ? -1 : 1,
                                    wheel_smoothing_);
        reveal_scrollbar(*container);
        return true;
    }
    // A press that is not a primary-button press on a track, and the release that follows a
    // consumed track click, flow on as normal events; the release has nothing pressed to complete.
    return false;
}

} // namespace tessera::ui
