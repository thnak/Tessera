// SPDX-License-Identifier: MIT

#pragma once

// OverlayBinding (docs/design/overlay-lowering.md, ADR-081, issues #1048 and #1059): the engine
// side of a declarative `<Overlay open anchor>` element. A component owns one binding; its `open`
// prop is the only input that opens or closes the entry, so the open state stays the component's (a
// controlled overlay, as Switch and Checkbox are). The content is built by the owning component's
// own code into the content root the host provides, so state and handlers are the component's and
// no second instance exists.

#include "tessera/ui/overlay/overlay.hpp"
#include "tessera/ui/scene/focus.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui {

// The closed tokens of an `<Overlay>` `side` and `align` (jsx-intrinsics-v1/elements-other.md
// section 4.2). Generated code maps a token-valued expression through these; a token outside the
// set (the compiler checks literals, but a runtime string can be anything) yields `fallback`, so a
// bad value degrades to the documented default and never throws.
[[nodiscard]] OverlaySide overlay_side_from_token(std::string_view token, OverlaySide fallback);
[[nodiscard]] OverlayAlign overlay_align_from_token(std::string_view token, OverlayAlign fallback);

class OverlayBinding {
public:
    // `base` carries the static options (id, layer, priority, focus, dismissal flags, placement
    // side, align and gap, persistent). Its `mount`, `on_dismiss` and the anchor of its placement
    // are replaced by the binding's own. `host` is borrowed and must outlive the binding.
    OverlayBinding(OverlayHost& host, OverlaySpec base);
    ~OverlayBinding();

    OverlayBinding(const OverlayBinding&) = delete;
    OverlayBinding& operator=(const OverlayBinding&) = delete;

    // Builds the content; read when the host mounts, so it may be set before or after update().
    void set_content(std::function<void(Node& content)> content);
    // The anchor node of the next open (0: a window anchor when the base has a placement). A change
    // while open does not move the entry; close and reopen to re-anchor. A non-zero node also
    // clears any point anchor (see set_anchor_point) and stable-id anchor (set_anchor_id), so the
    // last anchor written wins.
    void set_anchor(NodeId node) noexcept {
        anchor_ = node;
        if (node != 0) {
            anchor_point_.reset();
            anchor_id_.clear();
        }
    }
    // The stable-id anchor of the next open (issue #1616): the element id of a node owned by
    // another component. Unlike the ref and point anchors, a non-empty id retargets a live entry
    // on the next update() as well, so a step change moves the callout, ring and cutout without a
    // close. Precedence: point, then stable id, then node ref. Setting a non-empty id clears the
    // point and node anchors; an empty id clears the stable-id anchor.
    void set_anchor_id(std::string_view id);
    // The point anchor of the next open (issue #1327, ADR-081 decision 3): a window-logical point
    // for a context menu at the pointer, placed with `OverlayAnchor::at(Rect{x, y, 0, 0})` in
    // preference to the node anchor; it reads like the reactive options below, so a change while
    // open does not move the entry -- close and reopen to apply it. Setting a point clears the node
    // anchor; `set_anchor(0)` keeps the point (a generated update writes the ref read and the point
    // on the same frame, in that order). A non-finite coordinate counts as 0, as placement does.
    void set_anchor_point(float x, float y);
    // Reactive options (ADR-100): a component whose `<Overlay>` writes `side`, `align`, `gap` or a
    // dismissal flag as an expression calls these with the current value before each update(). Like
    // the anchor, a value is read when the entry opens; a change while open does not move or
    // reconfigure the live entry, so close and reopen to apply it.
    void set_side(OverlaySide side);
    void set_align(OverlayAlign align);
    void set_gap(float gap);
    void set_dismiss_on_escape(bool value) noexcept {
        base_.dismiss_on_escape = value;
    }
    void set_dismiss_on_outside(bool value) noexcept {
        base_.dismiss_on_outside = value;
    }
    void set_persistent(bool value) noexcept {
        base_.persistent = value;
    }
    // The subtree `focus_first` descends into (see OverlaySpec::first_focusable_id). Generated
    // code writes it before each `update` (the Overlay child's live id, or a `focusScope` ref's
    // node id), so a request made on the open edge resolves by id. While the entry is open the
    // write also retargets the live entry, so a descent requested after the subtree inside
    // changed (a swapped sheet panel) lands in the new interior rather than in the scope
    // snapshotted at the open edge `update`. Defined out of line: `State` is complete only in
    // the translation unit.
    void set_first_focusable_id(NodeId node);
    // Runs with the content root just before the host destroys it, on every close path. The owner
    // takes back what it built into the content here, so its nodes outlive the entry (ADR-081). It
    // is dropped by the destructor, so a close after the owner is gone never calls into it.
    void set_unmount(std::function<void(Node& content)> callback);
    // Runs after the host dismissed the entry (Escape, back, outside press, blur) and the binding
    // forgot it, so the owner can set its `open` state to false. Not called for update(false).
    void set_on_dismiss(std::function<void(OverlayDismissReason)> callback);

    // The value of the `open` prop. Acts on edges of the requested value, not on the live state: a
    // false to true edge opens, a true to false edge closes the entry if it is still open. A host
    // dismissal while the prop stays true leaves the entry closed until the prop goes false and
    // true again, which is what a controlled prop that ignored onDismiss means.
    void update(bool open);

    // Moves focus into this entry's content (an `OverlayFocus::First` binding): to the first
    // focusable node of the subtree `first_focusable_id` names. A handler runs before the
    // `apply_state` that carries its changes into `update` — the open edge, or a swap of the
    // content inside an already-open entry — so the request is always kept pending (here before
    // the handle exists, on the entry once it does) and resolved by the host's per-frame
    // `apply_focus` after layout, when the new content is in the tree. The host close restores
    // the previous target while focus is still inside, exactly as for
    // `OverlayFocus::Content`. `focus_manager` is the component's (borrowed, null quietly
    // no-ops — and is not remembered, since there is nothing to act through at the edge without
    // it). A pending request reports false here; the move lands at the next frame drain.
    bool focus_first(FocusManager* focus_manager);

    // True from the request until the entry closes or is dismissed.
    [[nodiscard]] bool is_open() const;
    [[nodiscard]] OverlayHandle handle() const;

private:
    struct State;

    OverlayHost& host_;
    OverlaySpec base_;
    NodeId anchor_ = 0;
    std::optional<std::pair<float, float>> anchor_point_;
    std::string anchor_id_;
    std::string applied_anchor_id_;
    bool requested_ = false;
    // A `focus_first` that arrived before its open edge (the handler runs ahead of the
    // `apply_state` that calls `update`): applied on the next false-to-true edge in `update`.
    bool focus_first_pending_ = false;
    std::shared_ptr<State> state_;
};

} // namespace tessera::ui
