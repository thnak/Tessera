// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/behavior/behavior.hpp"
#include "tessera/ui/scene/drag_session.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>

// `draggable` (ADR-091, drag-and-drop-v1.md): `useDraggable(ref, {id, group, disabled, onDragStart,
// onDragEnd})` makes the ref's node something the user can lift by pointer, touch or keyboard. The
// output is `dragging`.
namespace tessera::ui::behavior {

class Draggable final : public Behavior {
public:
    Draggable() = default;
    ~Draggable() override;

    void attach(const Targets& targets, const Services& services, const ArgsView& args) override;
    void update(const ArgsView& args) override;
    void detach() override;
    [[nodiscard]] std::span<const OutputValue> outputs() const override;
    [[nodiscard]] std::uint32_t handler_for_binding(std::uint32_t fired) const override;
    [[nodiscard]] CallbackPayload payload_for_binding(std::uint32_t fired) const override;

private:
    void apply(const ArgsView& args);
    void sample();

    DragSource source_;
    bool made_focusable_ = false;
    std::uint32_t start_handler_ = 0;
    std::uint32_t end_handler_ = 0;
    std::array<OutputValue, 1> outputs_{};
};

// The factory this behavior's generated hook attaches (issue #1559).
[[nodiscard]] std::unique_ptr<Behavior> create_draggable();

} // namespace tessera::ui::behavior
