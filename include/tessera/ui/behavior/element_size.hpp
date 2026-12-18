// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/behavior/behavior.hpp"

#include <array>
#include <cstddef>

namespace tessera::ui::layout {
class LayoutReadModel;
}

// `element_size` (ADR-110, ADR-041, issue #1527): `useElementSize(ref)` reports the target's border
// box as `{ width, height }`, the substitute of `ResizeObserver` and `getBoundingClientRect`.
//
// **Why a read, not a layout request.** The behavior reads the boxes the last layout pass published
// (`LayoutReadModel`), so a value read in a frame is the previous pass's value and an observer
// never triggers a second layout. `tick` re-reads each frame; the owner compares the outputs hash
// to learn whether to re-render. An unmeasured target reports 0 x 0, the same "nothing known yet"
// answer `overflow` gives.
namespace tessera::ui::behavior {

class ElementSize final : public Behavior {
public:
    // The manifest's output order: `width`, `height`.
    static constexpr std::size_t kOutputCount = 2;

    ElementSize() = default;

    void attach(const Targets& targets, const Services& services, const ArgsView& args) override;
    void update(const ArgsView& args) override;
    void tick(double now_s) override;
    void detach() override;
    [[nodiscard]] std::span<const OutputValue> outputs() const override;

private:
    void measure();

    Node* target_ = nullptr;
    const layout::LayoutReadModel* model_ = nullptr;
    std::array<OutputValue, kOutputCount> outputs_{};
};

// The factory this behavior's generated hook attaches (issue #1559): one symbol per
// behavior, so generated code that uses this behavior links only this behavior.
[[nodiscard]] std::unique_ptr<Behavior> create_element_size();

} // namespace tessera::ui::behavior
