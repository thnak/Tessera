// SPDX-License-Identifier: MIT

// Row selection of a data grid (docs/specs/components/DataGrid.md section 4, ADR-109). Selection is
// by stable row id (the grid's row key), never by index, so it survives a sort, a page change and
// virtual scrolling: an unrealized row can be selected. The ids are one sorted vector, bounded by
// `capacity`; every mutation reports whether the selection changed so the caller redraws only then.
// Range selection runs over the `visible` order the caller passes (the current page or the
// filtered list); the anchor is the last plain or toggle click.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::ui::data_grid {

enum class SelectionMode : std::uint8_t {
    None,
    Single,
    Multiple,
};

// The header check box state for the rows in view.
enum class SelectAllState : std::uint8_t {
    None,
    Some,
    All,
};

struct ClickModifiers {
    bool toggle = false; // a check box or Ctrl/Cmd click: flip this row, keep the others
    bool range = false;  // Shift click: select from the anchor to this row
};

class SelectionModel {
public:
    explicit SelectionModel(SelectionMode mode = SelectionMode::None,
                            std::size_t capacity = 100000);

    [[nodiscard]] SelectionMode mode() const noexcept {
        return mode_;
    }
    // Switching to None clears; to Single keeps the anchor row only (or none). Returns whether the
    // selection changed.
    bool set_mode(SelectionMode mode);

    [[nodiscard]] std::size_t count() const noexcept {
        return ids_.size();
    }
    [[nodiscard]] bool contains(std::int64_t id) const noexcept;
    // The selected ids in ascending order.
    [[nodiscard]] std::span<const std::int64_t> ids() const noexcept {
        return ids_;
    }

    // One row click. None mode never changes. Single mode selects the row (a toggle click on the
    // selected row clears it). Multiple mode: plain = only this row; toggle = flip this row; range
    // = anchor..row in `visible` (an anchor not in `visible` makes it a plain click).
    bool click(std::int64_t id, std::span<const std::int64_t> visible, ClickModifiers modifiers);

    bool select_only(std::int64_t id);
    bool toggle(std::int64_t id);
    // Select every row of `visible` (Multiple only; stops at the capacity).
    bool select_all(std::span<const std::int64_t> visible);
    // Deselect the rows of `visible` (other pages stay selected).
    bool deselect(std::span<const std::int64_t> visible);
    bool clear();

    [[nodiscard]] SelectAllState state_of(std::span<const std::int64_t> visible) const noexcept;

private:
    bool insert(std::int64_t id);
    bool erase(std::int64_t id);

    SelectionMode mode_;
    std::size_t capacity_;
    std::vector<std::int64_t> ids_;
    std::int64_t anchor_ = 0;
    bool has_anchor_ = false;
};

} // namespace tessera::ui::data_grid
