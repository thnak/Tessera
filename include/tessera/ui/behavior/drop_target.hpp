// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/behavior/behavior.hpp"
#include "tessera/ui/scene/drag_session.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>

// `drop_target` (ADR-091, drag-and-drop-v1.md): `useDropTarget(ref, {group, disabled, onDrop,
// onFile, onFilesRejected, onFileEnter, onFileLeave})` declares that the ref's node accepts
// draggables of its group and, with `onFile` or `onFilesRejected`, files from the operating system.
// The output is `over`.
namespace tessera::ui::behavior {

class DropTargetBehavior final : public Behavior {
public:
    DropTargetBehavior() = default;
    ~DropTargetBehavior() override;

    void attach(const Targets& targets, const Services& services, const ArgsView& args) override;
    void update(const ArgsView& args) override;
    void detach() override;
    [[nodiscard]] std::span<const OutputValue> outputs() const override;
    [[nodiscard]] std::uint32_t handler_for_binding(std::uint32_t fired) const override;
    [[nodiscard]] CallbackPayload payload_for_binding(std::uint32_t fired) const override;

private:
    void apply(const ArgsView& args);
    void sample();

    // The index of the dropped file `fired` stands for, or the file count when it stands for none.
    [[nodiscard]] std::uint32_t file_of_binding(std::uint32_t fired) const;

    DropTarget target_;
    std::uint32_t drop_handler_ = 0;
    std::uint32_t file_handler_ = 0;
    std::uint32_t rejected_handler_ = 0;
    std::uint32_t enter_handler_ = 0;
    std::uint32_t leave_handler_ = 0;
    std::array<OutputValue, 1> outputs_{};
};

// The factory this behavior's generated hook attaches (issue #1559).
[[nodiscard]] std::unique_ptr<Behavior> create_drop_target();

} // namespace tessera::ui::behavior
