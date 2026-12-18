// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/behavior/behavior.hpp"

#include <array>
#include <cstddef>

// `intersection` (ADR-110, issue #1527): `useIntersection(ref, { threshold })` reports how much of
// the target is inside every scrolling ancestor's viewport, the substitute of
// `IntersectionObserver`.
//
// Outputs, in manifest order: `visible` (the intersected fraction is above zero and at least
// `threshold`) and `ratio` (intersected area over the target's area, 0 to 1).
//
// **What it reads.** The target's `world_bounds()` (transform and scroll applied) clipped against
// the `world_bounds()` of each ancestor that scrolls on an axis, so a row scrolled out of a list
// reports `visible = false` and a half-visible row 0.5, the way a browser's root-less observer does
// inside scroll containers. Like `element_size` it is a read of committed state, never a layout
// request; `tick` re-reads each frame and the owner compares the outputs hash. A target the last
// layout pass has not measured (when the host supplied the read model) reports not visible.
namespace tessera::ui::behavior {

class Intersection final : public Behavior {
public:
    // The manifest's output order: `visible`, `ratio`.
    static constexpr std::size_t kOutputCount = 2;

    Intersection() = default;

    void attach(const Targets& targets, const Services& services, const ArgsView& args) override;
    void update(const ArgsView& args) override;
    void tick(double now_s) override;
    void detach() override;
    [[nodiscard]] std::span<const OutputValue> outputs() const override;

private:
    void read_options(const ArgsView& args);
    void measure();

    Node* target_ = nullptr;
    const layout::LayoutReadModel* model_ = nullptr;
    double threshold_ = 0.0;
    std::array<OutputValue, kOutputCount> outputs_{};
};

// The factory this behavior's generated hook attaches (issue #1559): one symbol per
// behavior, so generated code that uses this behavior links only this behavior.
[[nodiscard]] std::unique_ptr<Behavior> create_intersection();

} // namespace tessera::ui::behavior
