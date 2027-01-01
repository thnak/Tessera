// SPDX-License-Identifier: MIT

// Column order and pinning of a data grid (docs/specs/components/DataGrid.md section 4.2, ADR-109).
// Columns are stable ids `0..count-1` (the declared order); the layout is the left-to-right order a
// caller renders its head cells and cells in. Pinned columns sit in a zone at the start or the end
// of the row and keep it: a column moves only inside its own zone (a reorder never carries a column
// across a pin edge), and pinning or unpinning is the only way to change zone. Plain C++ state that
// changes on a user action, never per frame; ids and the order are `uint32_t`.

#pragma once

#include "tessera/ui/data_grid/column_sizing.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::ui::data_grid {

enum class Pin : std::uint8_t {
    None,
    Start,
    End,
};

class ColumnLayout {
public:
    explicit ColumnLayout(std::size_t count);

    [[nodiscard]] std::size_t count() const noexcept {
        return order_.size();
    }
    // Column ids left to right: the start zone, the middle, the end zone.
    [[nodiscard]] std::span<const std::uint32_t> order() const noexcept {
        return order_;
    }
    [[nodiscard]] Pin pin_of(std::uint32_t id) const noexcept;
    // The visual index of `id`, or `count()` for an unknown id.
    [[nodiscard]] std::size_t position_of(std::uint32_t id) const noexcept;
    [[nodiscard]] std::size_t pinned_start_count() const noexcept {
        return start_count_;
    }
    [[nodiscard]] std::size_t pinned_end_count() const noexcept {
        return end_count_;
    }

    // Pins `id` to a zone (it joins the inner edge of that zone) or unpins it (it joins the inner
    // edge of the middle on the side it left). Returns whether anything changed.
    bool set_pin(std::uint32_t id, Pin pin);
    // Moves `id` by `delta` positions inside its zone, clamped to the zone. Returns whether it
    // moved.
    bool move_by(std::uint32_t id, int delta);
    // Moves `id` to the `index`-th position of its zone (clamped). Returns whether it moved.
    bool move_to(std::uint32_t id, std::size_t index);

private:
    [[nodiscard]] std::size_t zone_begin(Pin pin) const noexcept;
    [[nodiscard]] std::size_t zone_end(Pin pin) const noexcept;

    std::vector<std::uint32_t> order_;
    std::vector<Pin> pin_; // by id
    std::size_t start_count_ = 0;
    std::size_t end_count_ = 0;
};

// The `pinOffset` of a pinned column: how far from its edge it is held, the summed widths of the
// pinned columns of its zone outside it (start: those before it; end: those after it) plus `lead`
// (the select column's width for the start zone). `shown` is the ids rendered, left to right
// (`layout.order()`, or `ColumnVisibility::visible_order`). 0 for an unpinned or unlisted column.
[[nodiscard]] int pin_offset(const ColumnLayout& layout, const ColumnSizing& sizing,
                             std::span<const std::uint32_t> shown, std::uint32_t id,
                             int lead = 0) noexcept;

} // namespace tessera::ui::data_grid
