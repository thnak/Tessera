// SPDX-License-Identifier: MIT

// The drag session's state (ADR-091, drag-and-drop-v1.md): registration, arming, lift, targeting
// and drop. The visual and the autoscroll are in drag_session_motion.cpp; which input events reach
// the session is decided in drag_dispatch.cpp.

#include "node_lookup.hpp"
#include "tessera/ui/scene/drag_session.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::ui {
namespace {

bool keeps_its_own_drag(const Node& node) {
    return node.element_kind() == ElementKind::TextInput ||
           node.element_kind() == ElementKind::TextArea || node.role_kind() == AriaRole::Slider;
}

template<class Entry> Entry* entry_on(const std::vector<Entry*>& entries, const Node& node) {
    for (Entry* entry : entries) {
        if (entry->node == &node && entry->node_id == node.id()) {
            return entry;
        }
    }
    return nullptr;
}

bool inside(const Node* node, const Node& ancestor) {
    for (; node != nullptr; node = node->parent()) {
        if (node == &ancestor) {
            return true;
        }
    }
    return false;
}

std::string_view aria_label(const Node& node) {
    for (const AriaAttribute& attribute : node.aria_attributes()) {
        if (aria_key_from_name(attribute.name) == AriaKey::Label) {
            return attribute.value;
        }
    }
    return {};
}

} // namespace

DragSession::~DragSession() {
    for (DragSource* source : sources_) {
        source->session = nullptr;
    }
    for (DropTarget* target : targets_) {
        target->session = nullptr;
    }
}

void DragSession::add(DragSource& source) {
    source.session = this;
    source.serial = ++next_serial_;
    sources_.push_back(&source);
}

void DragSession::add(DropTarget& target) {
    target.session = this;
    target.serial = ++next_serial_;
    targets_.push_back(&target);
}

void DragSession::remove(DragSource& source) {
    if (source_ == &source) {
        // The behavior is going away, so there is nobody to call back: drop the session.
        reset(nullptr);
    }
    std::erase(sources_, &source);
    source.session = nullptr;
    source.dragging = false;
}

void DragSession::remove(DropTarget& target) {
    if (over_ == &target) {
        over_ = nullptr;
        changed_ = true;
    }
    std::erase(targets_, &target);
    target.session = nullptr;
    target.over = false;
}

bool DragSession::has_file_targets() const {
    return std::any_of(targets_.begin(), targets_.end(), [](const DropTarget* target) {
        return target->accepts_files && !target->disabled;
    });
}

bool DragSession::claims_scroll(std::uint32_t pointer_id) const {
    if (phase_ == Phase::Idle || keyboard_ || press_.pointer_id != pointer_id) {
        return false;
    }
    return phase_ == Phase::Dragging || press_.pointer_kind != PointerKind::Touch;
}

DragSource* DragSession::source_for_press(const Node& hit) const {
    if (sources_.empty()) {
        return nullptr;
    }
    for (const Node* node = &hit; node != nullptr; node = node->parent()) {
        if (keeps_its_own_drag(*node)) {
            return nullptr;
        }
        if (DragSource* source = entry_on(sources_, *node)) {
            return source->disabled ? nullptr : source;
        }
    }
    return nullptr;
}

DragSource* DragSession::source_on(const Node& node) const {
    DragSource* const source = entry_on(sources_, node);
    return source != nullptr && !source->disabled ? source : nullptr;
}

DropTarget* DragSession::target_on(const Node& node) const {
    DropTarget* const target = entry_on(targets_, node);
    return target != nullptr && accepts(*target) ? target : nullptr;
}

bool DragSession::accepts(const DropTarget& target) const {
    if (files_) {
        return !target.disabled && target.accepts_files;
    }
    return source_ != nullptr && !target.disabled && target.group == source_->group;
}

void DragSession::arm(DragSource& source, const InputEvent& press) {
    if (phase_ == Phase::Dragging) {
        return;
    }
    source_ = &source;
    press_ = press;
    x_ = press.x;
    y_ = press.y;
    keyboard_ = false;
    phase_ = Phase::Armed;
}

bool DragSession::armed_move(const InputEvent& move) {
    if (phase_ != Phase::Armed || move.pointer_id != press_.pointer_id) {
        return false;
    }
    x_ = move.x;
    y_ = move.y;
    const float dx = move.x - press_.x;
    const float dy = move.y - press_.y;
    if (std::sqrt(dx * dx + dy * dy) < kThresholdPx) {
        return false;
    }
    if (press_.pointer_kind == PointerKind::Touch) {
        disarm();
        return false;
    }
    return true;
}

void DragSession::disarm() {
    if (phase_ == Phase::Armed) {
        phase_ = Phase::Idle;
        source_ = nullptr;
    }
}

void DragSession::begin(Node& root, DragSource& source, bool keyboard) {
    source_ = &source;
    keyboard_ = keyboard;
    phase_ = Phase::Dragging;
    last_step_s_ = -1.0;
    hit_id_ = 0;
    source.dragging = true;
    source.dropped = false;
    changed_ = true;
    fire(source.binding(DragEventKind::Start));
    announce("Picked up", find_node_in(root, source.node_id), source.id);
}

void DragSession::lift_pointer(Node& root) {
    if (phase_ != Phase::Armed || find_node_in(root, source_->node_id) != source_->node) {
        disarm();
        return;
    }
    const rendering::rhi::Rect bounds = source_->node->world_bounds();
    grab_x_ = press_.x - bounds.x;
    grab_y_ = press_.y - bounds.y;
    begin(root, *source_, false);
}

void DragSession::lift_keyboard(Node& root, DragSource& source) {
    if (phase_ == Phase::Dragging) {
        return;
    }
    press_ = {};
    begin(root, source, true);
}

void DragSession::move(Node& root, float x, float y) {
    x_ = x;
    y_ = y;
    refresh(root);
}

void DragSession::refresh(Node& root) {
    if (files_) {
        retarget(root);
        return;
    }
    if (phase_ != Phase::Dragging || keyboard_) {
        return;
    }
    restore_visual(root);
    retarget(root);
    apply_visual(root);
}

void DragSession::retarget(Node& root) {
    Node* const source_node = files_ ? nullptr : find_node_in(root, source_->node_id);
    Node* const hit = root.hit_test_deep(x_, y_);
    hit_id_ = hit != nullptr ? hit->id() : 0;
    DropTarget* found = nullptr;
    for (const Node* node = hit; node != nullptr && found == nullptr; node = node->parent()) {
        if (source_node == nullptr || !inside(node, *source_node)) {
            found = target_on(*node);
        }
    }
    set_over(found);
}

void DragSession::set_over(DropTarget* target) {
    if (over_ == target) {
        return;
    }
    if (over_ != nullptr && files_) {
        fire(over_->binding(DragEventKind::FileLeave));
    }
    clear_over();
    over_ = target;
    changed_ = true;
    if (over_ != nullptr) {
        over_->over = true;
        if (files_) {
            fire(over_->binding(DragEventKind::FileEnter));
        }
        announce("Over", over_->node, "a drop target");
    }
}

void DragSession::clear_over() {
    if (over_ != nullptr) {
        over_->over = false;
        over_ = nullptr;
        changed_ = true;
    }
}

void DragSession::file_move(Node& root, float x, float y) {
    if (phase_ == Phase::Dragging) {
        return;
    }
    disarm();
    x_ = x;
    y_ = y;
    files_ = true;
    retarget(root);
}

void DragSession::file_leave(Node& root) {
    (void)root;
    if (!files_) {
        return;
    }
    set_over(nullptr);
    files_ = false;
    last_step_s_ = -1.0;
    changed_ = true;
}

void DragSession::file_drop(Node& root, float x, float y, FileList files) {
    if (phase_ == Phase::Dragging) {
        return;
    }
    file_move(root, x, y);
    DropTarget* const target = over_;
    if (target != nullptr && find_node_in(root, target->node_id) == target->node) {
        const rendering::rhi::Rect bounds = target->node->world_bounds();
        target->drop_x = x - bounds.x;
        target->drop_y = y - bounds.y;
        target->dropped = std::move(files);
        filter_by_accept(target->dropped, target->accept);
        const auto count = static_cast<std::uint32_t>(target->dropped.paths.size());
        for (std::uint32_t i = 0; i < count; ++i) {
            fire(target->binding(DragEventKind::File, i));
        }
        if (target->dropped.rejected > 0) {
            fire(target->binding(DragEventKind::FilesRejected));
        }
        announce("Dropped on", target->node, "a drop target");
    }
    clear_over();
    files_ = false;
    last_step_s_ = -1.0;
    changed_ = true;
}

void DragSession::cycle(Node& root, int direction) {
    if (phase_ != Phase::Dragging) {
        return;
    }
    // Accepting targets in document order, with the source's own place among them.
    std::vector<DropTarget*> order;
    std::size_t source_at = 0;
    const auto walk = [&](const auto& self, Node& node) -> void {
        if (&node == source_->node) {
            source_at = order.size();
            return; // a source never drops into itself
        }
        if (DropTarget* target = target_on(node)) {
            order.push_back(target);
        }
        for (const auto& child : node.live_children()) {
            self(self, *child);
        }
    };
    walk(walk, root);
    if (order.empty()) {
        return;
    }
    const std::size_t count = order.size();
    const auto current = std::find(order.begin(), order.end(), over_);
    std::size_t next = 0;
    if (current != order.end()) {
        const auto at = static_cast<std::size_t>(current - order.begin());
        next = (at + (direction > 0 ? 1 : count - 1)) % count;
    } else {
        next = direction > 0 ? source_at % count : (source_at + count - 1) % count;
    }
    set_over(order[next]);
    (void)scroll_into_view(*order[next]->node);
}

void DragSession::drop(Node& root) {
    end(root, true);
}

void DragSession::cancel(Node& root) {
    end(root, false);
}

void DragSession::end(Node& root, bool commit) {
    if (phase_ != Phase::Dragging) {
        disarm();
        return;
    }
    restore_visual(root);
    DragSource& source = *source_;
    DropTarget* const target = commit ? over_ : nullptr;
    source.dragging = false;
    source.dropped = target != nullptr;
    // The source hears first: a drop handler may move and remount it.
    fire(source.binding(DragEventKind::End));
    if (target != nullptr && find_node_in(root, target->node_id) == target->node) {
        const rendering::rhi::Rect bounds = target->node->world_bounds();
        target->drop_id = source.id;
        target->drop_x = keyboard_ ? bounds.width * 0.5f : x_ - bounds.x;
        target->drop_y = keyboard_ ? bounds.height * 0.5f : y_ - bounds.y;
        fire(target->binding(DragEventKind::Drop));
        announce("Dropped on", target->node, "a drop target");
    } else {
        announce(commit ? "Not dropped" : "Cancelled", nullptr, {});
    }
    set_over(nullptr);
    phase_ = Phase::Idle;
    source_ = nullptr;
    changed_ = true;
}

void DragSession::reset(Node* root) {
    if (root != nullptr) {
        restore_visual(*root);
    }
    visual_ = false;
    raised_.clear();
    clear_over();
    files_ = false;
    if (source_ != nullptr) {
        source_->dragging = false;
        changed_ = true;
    }
    source_ = nullptr;
    phase_ = Phase::Idle;
    fired_count_ = 0;
}

void DragSession::fire(std::uint32_t binding) {
    if (fired_count_ < fired_.size()) {
        fired_[fired_count_++] = binding;
    }
}

void DragSession::announce(std::string_view prefix, const Node* node,
                           std::string_view fallback) const {
    if (announce_ == nullptr) {
        return;
    }
    std::string text;
    text += prefix;
    std::string_view label = node != nullptr ? aria_label(*node) : std::string_view{};
    if (label.empty()) {
        label = fallback;
    }
    if (!label.empty()) {
        text += ' ';
        text += label;
    }
    announce_(announce_user_, text);
}

} // namespace tessera::ui
