// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/scene/drag_entry.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The drag session of one `InputRouter` (ADR-091, docs/specs/drag-and-drop-v1.md): an in-app
// drag, or files dragged in from the operating system. The router decides which input events belong
// to a drag; this class holds the state: the registered sources and targets, the lifted item, the
// target under it, the drag visual and the autoscroll.
namespace tessera::ui {

class DragSession {
public:
    static constexpr float kThresholdPx = 8.0f;
    static constexpr float kAutoscrollEdgePx = 40.0f;
    static constexpr float kAutoscrollMaxSpeed = 900.0f; // logical px per second
    static constexpr double kAutoscrollMaxStep = 1.0 / 30.0;
    // Enter, leave and rejection around the files of one drop.
    static constexpr std::size_t kMaxFired = kMaxDropFiles + 8;
    // Puts the dragged node and its ancestors above their siblings for the duration.
    static constexpr int kDragZIndex = 1 << 20;

    enum class Phase : std::uint8_t { Idle, Armed, Dragging };

    // Where the announcements go (the window's announcement queue); the behaviors supply it, so the
    // scene does not link the accessibility library.
    using AnnounceFn = void (*)(void* user, std::string_view text);

    DragSession() = default;
    ~DragSession();

    DragSession(const DragSession&) = delete;
    DragSession& operator=(const DragSession&) = delete;

    void add(DragSource& source);
    void add(DropTarget& target);
    void remove(DragSource& source);
    void remove(DropTarget& target);
    void set_announcer(AnnounceFn sink, void* user) {
        announce_ = sink;
        announce_user_ = user;
    }

    [[nodiscard]] Phase phase() const {
        return phase_;
    }
    [[nodiscard]] bool dragging() const {
        return phase_ == Phase::Dragging;
    }
    [[nodiscard]] bool keyboard() const {
        return dragging() && keyboard_;
    }
    [[nodiscard]] const DragSource* source() const {
        return phase_ == Phase::Idle ? nullptr : source_;
    }
    [[nodiscard]] const DropTarget* over() const {
        return over_;
    }
    [[nodiscard]] std::uint32_t pointer_id() const {
        return press_.pointer_id;
    }
    // The press that armed the session.
    [[nodiscard]] const InputEvent& press_event() const {
        return press_;
    }
    // True when a pan gesture of this pointer must not scroll: a lifted item, or a mouse or pen
    // press on a source (a touch press still scrolls until the long press lifts it).
    [[nodiscard]] bool claims_scroll(std::uint32_t pointer_id) const;
    // True while a touch press waits for its long press.
    [[nodiscard]] bool awaiting_long_press() const {
        return phase_ == Phase::Armed && press_.pointer_kind == PointerKind::Touch;
    }

    // The source a press on `hit` may lift: the nearest registered, enabled source around it, or
    // null when a text field or a slider sits in between and keeps the drag for itself.
    [[nodiscard]] DragSource* source_for_press(const Node& hit) const;
    // The enabled source registered on exactly `node`, for the keyboard lift.
    [[nodiscard]] DragSource* source_on(const Node& node) const;

    void arm(DragSource& source, const InputEvent& press);
    // A move of the armed pointer: true when it must lift now. A touch that moves instead of
    // holding disarms, so the content scrolls.
    [[nodiscard]] bool armed_move(const InputEvent& move);
    void disarm();

    // Lifts the source: the armed one for a pointer, `source` for the keyboard.
    void lift_pointer(Node& root);
    void lift_keyboard(Node& root, DragSource& source);
    // The pointer moved to (x, y) in scene coordinates.
    void move(Node& root, float x, float y);
    // Keyboard: the next (+1) or previous (-1) accepting target in document order.
    void cycle(Node& root, int direction);
    void drop(Node& root);
    void cancel(Node& root);
    // Files from the operating system are over the window at (x, y) in scene coordinates. Ignored
    // while an in-app item is lifted.
    void file_move(Node& root, float x, float y);
    // The files left the window or the source cancelled.
    void file_leave(Node& root);
    // The files were dropped at (x, y): the target there takes them, if any does.
    void file_drop(Node& root, float x, float y, FileList files);
    [[nodiscard]] bool files_over() const {
        return files_;
    }
    // True while an enabled target takes files: a window then advertises itself to the OS.
    [[nodiscard]] bool has_file_targets() const;

    // Finds the target again and re-places the visual, after the scene moved under the pointer.
    void refresh(Node& root);
    // One frame of edge autoscroll. True while it scrolls, so the loop keeps ticking.
    bool step(Node& root, double now_s);
    // Drops any session without firing callbacks (a router reset).
    void reset(Node* root);

    // Binding ids of the callbacks the last events fired, in order; cleared by `clear_fired`.
    [[nodiscard]] std::span<const std::uint32_t> fired() const {
        return {fired_.data(), fired_count_};
    }
    void clear_fired() {
        fired_count_ = 0;
    }
    // True once after the source or the target changed, so the owner refreshes behavior outputs.
    [[nodiscard]] bool take_changed() {
        const bool changed = changed_;
        changed_ = false;
        return changed;
    }

private:
    struct Raised {
        NodeId id = 0;
        int z_index = 0;
    };

    void begin(Node& root, DragSource& source, bool keyboard);
    void end(Node& root, bool commit);
    void retarget(Node& root);
    void set_over(DropTarget* target);
    // `set_over` without the file enter/leave callbacks: after a drop or a removal.
    void clear_over();
    void apply_visual(Node& root);
    void restore_visual(Node& root);
    void fire(std::uint32_t binding);
    void announce(std::string_view prefix, const Node* node, std::string_view fallback) const;
    [[nodiscard]] DropTarget* target_on(const Node& node) const;
    [[nodiscard]] bool accepts(const DropTarget& target) const;

    std::vector<DragSource*> sources_;
    std::vector<DropTarget*> targets_;
    std::vector<Raised> raised_;
    Phase phase_ = Phase::Idle;
    bool keyboard_ = false;
    bool changed_ = false;
    // A file drag is over the window; never true while `phase_` is Dragging.
    bool files_ = false;
    DragSource* source_ = nullptr;
    DropTarget* over_ = nullptr;
    InputEvent press_{};
    float x_ = 0.0f;
    float y_ = 0.0f;
    float grab_x_ = 0.0f;
    float grab_y_ = 0.0f;
    // The source's own transform while the drag one is applied.
    rendering::rhi::Mat3 original_{};
    rendering::rhi::Mat3 applied_{};
    bool visual_ = false;
    // The deepest node under the pointer at the last retarget, where autoscroll starts.
    NodeId hit_id_ = 0;
    double last_step_s_ = -1.0;
    std::array<std::uint32_t, kMaxFired> fired_{};
    std::size_t fired_count_ = 0;
    std::uint32_t next_serial_ = 0;
    AnnounceFn announce_ = nullptr;
    void* announce_user_ = nullptr;
};

} // namespace tessera::ui
