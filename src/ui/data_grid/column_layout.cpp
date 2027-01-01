// SPDX-License-Identifier: MIT

#include "tessera/ui/data_grid/column_layout.hpp"

#include <algorithm>
#include <numeric>

namespace tessera::ui::data_grid {

ColumnLayout::ColumnLayout(std::size_t count)
    : order_(count),
      pin_(count, Pin::None) {
    std::iota(order_.begin(), order_.end(), std::uint32_t{0});
}

Pin ColumnLayout::pin_of(std::uint32_t id) const noexcept {
    return id < pin_.size() ? pin_[id] : Pin::None;
}

std::size_t ColumnLayout::position_of(std::uint32_t id) const noexcept {
    const auto it = std::find(order_.begin(), order_.end(), id);
    return static_cast<std::size_t>(it - order_.begin());
}

std::size_t ColumnLayout::zone_begin(Pin pin) const noexcept {
    switch (pin) {
    case Pin::Start:
        return 0;
    case Pin::None:
        return start_count_;
    case Pin::End:
        return order_.size() - end_count_;
    }
    return 0;
}

std::size_t ColumnLayout::zone_end(Pin pin) const noexcept {
    switch (pin) {
    case Pin::Start:
        return start_count_;
    case Pin::None:
        return order_.size() - end_count_;
    case Pin::End:
        return order_.size();
    }
    return 0;
}

bool ColumnLayout::set_pin(std::uint32_t id, Pin pin) {
    if (id >= pin_.size() || pin_[id] == pin) {
        return false;
    }
    const std::size_t from = position_of(id);
    const Pin old = pin_[id];
    // Leave the old zone first, so the zone bounds below describe the other zones as they are.
    if (old == Pin::Start) {
        --start_count_;
    } else if (old == Pin::End) {
        --end_count_;
    }
    pin_[id] = pin;
    // Where the column lands, in the order with the updated zone sizes: the inner edge of the zone
    // it joins, or the edge of the middle next to the zone it left.
    std::size_t to = 0;
    if (pin == Pin::Start) {
        ++start_count_;
        to = start_count_ - 1;
    } else if (pin == Pin::End) {
        ++end_count_;
        to = order_.size() - end_count_;
    } else {
        to = old == Pin::Start ? start_count_ : order_.size() - end_count_ - 1;
    }
    if (from < to) {
        std::rotate(order_.begin() + static_cast<std::ptrdiff_t>(from),
                    order_.begin() + static_cast<std::ptrdiff_t>(from) + 1,
                    order_.begin() + static_cast<std::ptrdiff_t>(to) + 1);
    } else if (to < from) {
        std::rotate(order_.begin() + static_cast<std::ptrdiff_t>(to),
                    order_.begin() + static_cast<std::ptrdiff_t>(from),
                    order_.begin() + static_cast<std::ptrdiff_t>(from) + 1);
    }
    return true;
}

bool ColumnLayout::move_to(std::uint32_t id, std::size_t index) {
    if (id >= pin_.size()) {
        return false;
    }
    const std::size_t begin = zone_begin(pin_[id]);
    const std::size_t end = zone_end(pin_[id]);
    const std::size_t to = std::min(begin + index, end - 1);
    const std::size_t from = position_of(id);
    if (from == to) {
        return false;
    }
    if (from < to) {
        std::rotate(order_.begin() + static_cast<std::ptrdiff_t>(from),
                    order_.begin() + static_cast<std::ptrdiff_t>(from) + 1,
                    order_.begin() + static_cast<std::ptrdiff_t>(to) + 1);
    } else {
        std::rotate(order_.begin() + static_cast<std::ptrdiff_t>(to),
                    order_.begin() + static_cast<std::ptrdiff_t>(from),
                    order_.begin() + static_cast<std::ptrdiff_t>(from) + 1);
    }
    return true;
}

bool ColumnLayout::move_by(std::uint32_t id, int delta) {
    if (id >= pin_.size()) {
        return false;
    }
    const std::size_t begin = zone_begin(pin_[id]);
    const long long inside =
        static_cast<long long>(position_of(id)) - static_cast<long long>(begin);
    const long long wanted = std::max<long long>(0, inside + delta);
    return move_to(id, static_cast<std::size_t>(wanted));
}

int pin_offset(const ColumnLayout& layout, const ColumnSizing& sizing,
               std::span<const std::uint32_t> shown, std::uint32_t id, int lead) noexcept {
    const Pin pin = layout.pin_of(id);
    const auto at = std::find(shown.begin(), shown.end(), id);
    if (pin == Pin::None || at == shown.end()) {
        return 0;
    }
    const auto first = pin == Pin::Start ? shown.begin() : at + 1;
    const auto last = pin == Pin::Start ? at : shown.end();
    int offset = pin == Pin::Start ? lead : 0;
    for (auto it = first; it != last; ++it) {
        if (layout.pin_of(*it) == pin) {
            offset += sizing.width(*it);
        }
    }
    return offset;
}

} // namespace tessera::ui::data_grid
