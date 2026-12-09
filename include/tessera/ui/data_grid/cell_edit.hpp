// SPDX-License-Identifier: MIT

// Inline cell editing state of a data grid (docs/specs/components/DataGrid.md section 4.2,
// ADR-109). One cell at a time is in edit mode: `begin` opens it with the cell's text as the draft,
// the editor reports each change through `set_draft`, and `commit` or `cancel` closes it and says
// what the caller should do (store the value for the row id, or drop the draft). A cell is named by
// the stable row id and the column id, so a sort or a page change under an open editor does not
// move the edit to another row. The draft is one string that allocates when the text changes, not
// per frame. The session never touches the data: the result of `commit` is the caller's to apply.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::ui::data_grid {

struct CellRef {
    std::int64_t row_id = 0;
    std::uint32_t column = 0;

    friend constexpr bool operator==(const CellRef&, const CellRef&) noexcept = default;
};

enum class EditOutcome : std::uint8_t {
    None,      // nothing was being edited
    Committed, // `value` is the new text of `cell`
    Cancelled, // the draft is dropped
    Rejected,  // the caller found the draft invalid: the editor stays open
};

struct EditResult {
    EditOutcome outcome = EditOutcome::None;
    CellRef cell{};
    std::string value;
};

class EditSession {
public:
    [[nodiscard]] bool editing() const noexcept {
        return editing_;
    }
    [[nodiscard]] bool is_editing(CellRef cell) const noexcept {
        return editing_ && cell_ == cell;
    }
    [[nodiscard]] const CellRef& cell() const noexcept {
        return cell_;
    }
    [[nodiscard]] const std::string& draft() const noexcept {
        return draft_;
    }
    // Whether the draft differs from the text the editor opened with.
    [[nodiscard]] bool dirty() const noexcept {
        return editing_ && draft_ != initial_;
    }

    // Opens `cell` with `text` as the draft. Refused (false) while another cell is open, so a
    // caller commits or cancels first; reopening the open cell is a no-op that returns true.
    bool begin(CellRef cell, std::string_view text);
    void set_draft(std::string_view text);
    // Closes the editor with the draft. `valid` is the caller's verdict on the draft: when false
    // the editor stays open and the outcome is Rejected. An unchanged draft still commits (the
    // caller sees the same text), so Enter always closes a valid editor.
    EditResult commit(bool valid = true);
    EditResult cancel();

private:
    bool editing_ = false;
    CellRef cell_{};
    std::string initial_;
    std::string draft_;
};

} // namespace tessera::ui::data_grid
