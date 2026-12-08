// SPDX-License-Identifier: MIT
//
// ChartBrush: the range-selection model of an options chart (docs/design/chart-interaction.md
// section 2). A selection window over the full data domain with two drag handles, a draggable
// body, a new-selection drag in the empty track, and keyboard steps. Pure state in domain units:
// the owner maps a pixel to a domain value with its plot rectangle. No clock, no allocation.

#pragma once

#include "tessera/ui/chart/chart_viewport.hpp"

#include <cstdint>

namespace tessera::ui::chart {

enum class ChartBrushHandle : std::uint8_t {
    None,    // no selection, or the position is not over a selection and a drag cannot start
    Start,   // the lower handle
    End,     // the upper handle
    Body,    // between the handles
    Outside, // empty track: a drag starts a new selection
};

enum class ChartBrushStep : std::uint8_t {
    MoveLeft,    // the whole window toward the lower end
    MoveRight,   // toward the upper end
    GrowStart,   // the lower handle moves out (lower)
    ShrinkStart, // the lower handle moves in
    GrowEnd,     // the upper handle moves out (higher)
    ShrinkEnd,   // the upper handle moves in
    SelectAll,   // the whole domain
};

class ChartBrush {
public:
    ChartBrush() = default;
    // `min_span` is the narrowest window as a fraction of the domain; `step` is the keyboard step
    // as a fraction of the domain.
    explicit ChartBrush(ChartWindow domain, double min_span = 0.02, double step = 0.05);

    // Sets the domain (data changed); the window is clamped into it.
    void set_domain(ChartWindow domain);
    [[nodiscard]] const ChartWindow& domain() const noexcept {
        return domain_;
    }
    // The selection window; the whole domain until one is set. False for an invalid window.
    bool set_window(ChartWindow window);
    [[nodiscard]] const ChartWindow& window() const noexcept {
        return window_;
    }
    [[nodiscard]] bool selected() const noexcept {
        return window_.span() < domain_.span() * (1.0 - 1e-9);
    }

    // What lies under `position` (a domain value). `slop` is the handle half-width in domain
    // units; the handles win over the body where they overlap.
    [[nodiscard]] ChartBrushHandle hit(double position, double slop) const noexcept;

    // Drag. Start and End move one edge (clamped by the other edge and the min span), Body moves
    // the window keeping its span, Outside creates a window from `position` that follows the drag.
    // None does not start. True when a drag began.
    bool begin_drag(ChartBrushHandle handle, double position) noexcept;
    // True when the window changed.
    bool drag_to(double position) noexcept;
    // Ends the drag; false when none was active.
    bool end_drag() noexcept;
    [[nodiscard]] bool dragging() const noexcept {
        return handle_ != ChartBrushHandle::None;
    }

    // Keyboard: one step of the configured size. True when the window changed.
    bool step(ChartBrushStep action) noexcept;

private:
    bool apply(double lo, double hi) noexcept;

    ChartWindow domain_;
    ChartWindow window_;
    double min_span_ = 0.02;
    double step_ = 0.05;
    ChartBrushHandle handle_ = ChartBrushHandle::None;
    double grab_ = 0.0;   // Body: pointer offset from the window start
    double anchor_ = 0.0; // Outside: the fixed edge of the new window
};

} // namespace tessera::ui::chart
