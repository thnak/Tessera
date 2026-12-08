// SPDX-License-Identifier: MIT

#include "tessera/ui/data_grid/selection_model.hpp"

#include <algorithm>

namespace tessera::ui::data_grid {

SelectionModel::SelectionModel(SelectionMode mode, std::size_t capacity)
    : mode_(mode),
      capacity_(capacity) {}

bool SelectionModel::contains(std::int64_t id) const noexcept {
    return std::binary_search(ids_.begin(), ids_.end(), id);
}

bool SelectionModel::insert(std::int64_t id) {
    const auto at = std::lower_bound(ids_.begin(), ids_.end(), id);
    if ((at != ids_.end() && *at == id) || ids_.size() >= capacity_) {
        return false;
    }
    ids_.insert(at, id);
    return true;
}

bool SelectionModel::erase(std::int64_t id) {
    const auto at = std::lower_bound(ids_.begin(), ids_.end(), id);
    if (at == ids_.end() || *at != id) {
        return false;
    }
    ids_.erase(at);
    return true;
}

bool SelectionModel::set_mode(SelectionMode mode) {
    mode_ = mode;
    if (mode == SelectionMode::None) {
        has_anchor_ = false;
        return clear();
    }
    if (mode == SelectionMode::Single && ids_.size() > 1) {
        const std::int64_t keep = has_anchor_ && contains(anchor_) ? anchor_ : ids_.front();
        ids_.assign(1, keep);
        return true;
    }
    return false;
}

bool SelectionModel::select_only(std::int64_t id) {
    if (mode_ == SelectionMode::None) {
        return false;
    }
    anchor_ = id;
    has_anchor_ = true;
    if (ids_.size() == 1 && ids_.front() == id) {
        return false;
    }
    ids_.assign(1, id);
    return true;
}

bool SelectionModel::toggle(std::int64_t id) {
    if (mode_ == SelectionMode::None) {
        return false;
    }
    anchor_ = id;
    has_anchor_ = true;
    if (erase(id)) {
        return true;
    }
    if (mode_ == SelectionMode::Single) {
        ids_.assign(1, id);
        return true;
    }
    return insert(id);
}

bool SelectionModel::click(std::int64_t id, std::span<const std::int64_t> visible,
                           ClickModifiers modifiers) {
    if (mode_ == SelectionMode::None) {
        return false;
    }
    if (mode_ == SelectionMode::Single) {
        return modifiers.toggle ? toggle(id) : select_only(id);
    }
    if (modifiers.range && has_anchor_) {
        const auto from = std::find(visible.begin(), visible.end(), anchor_);
        const auto to = std::find(visible.begin(), visible.end(), id);
        if (from != visible.end() && to != visible.end()) {
            const auto lo = std::min(from, to);
            const auto hi = std::max(from, to);
            const std::vector<std::int64_t> before = ids_;
            ids_.clear();
            for (auto it = lo; it != hi + 1; ++it) {
                (void)insert(*it);
            }
            return ids_ != before;
        }
    }
    return modifiers.toggle ? toggle(id) : select_only(id);
}

bool SelectionModel::select_all(std::span<const std::int64_t> visible) {
    if (mode_ != SelectionMode::Multiple) {
        return false;
    }
    bool changed = false;
    for (const std::int64_t id : visible) {
        changed = insert(id) || changed;
    }
    return changed;
}

bool SelectionModel::deselect(std::span<const std::int64_t> visible) {
    bool changed = false;
    for (const std::int64_t id : visible) {
        changed = erase(id) || changed;
    }
    return changed;
}

bool SelectionModel::clear() {
    const bool changed = !ids_.empty();
    ids_.clear();
    return changed;
}

SelectAllState SelectionModel::state_of(std::span<const std::int64_t> visible) const noexcept {
    std::size_t hit = 0;
    for (const std::int64_t id : visible) {
        hit += contains(id) ? 1 : 0;
    }
    if (hit == 0) {
        return SelectAllState::None;
    }
    return hit == visible.size() ? SelectAllState::All : SelectAllState::Some;
}

} // namespace tessera::ui::data_grid
