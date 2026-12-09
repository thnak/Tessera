// SPDX-License-Identifier: MIT

#include "tessera/ui/data_grid/cell_edit.hpp"

#include <utility>

namespace tessera::ui::data_grid {

bool EditSession::begin(CellRef cell, std::string_view text) {
    if (editing_) {
        return cell_ == cell;
    }
    editing_ = true;
    cell_ = cell;
    initial_.assign(text);
    draft_.assign(text);
    return true;
}

void EditSession::set_draft(std::string_view text) {
    if (editing_) {
        draft_.assign(text);
    }
}

EditResult EditSession::commit(bool valid) {
    if (!editing_) {
        return {};
    }
    if (!valid) {
        return {EditOutcome::Rejected, cell_, draft_};
    }
    EditResult result{EditOutcome::Committed, cell_, std::move(draft_)};
    editing_ = false;
    initial_.clear();
    draft_.clear();
    return result;
}

EditResult EditSession::cancel() {
    if (!editing_) {
        return {};
    }
    EditResult result{EditOutcome::Cancelled, cell_, {}};
    editing_ = false;
    initial_.clear();
    draft_.clear();
    return result;
}

} // namespace tessera::ui::data_grid
