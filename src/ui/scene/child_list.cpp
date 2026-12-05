// SPDX-License-Identifier: MIT

#include "tessera/ui/scene/child_list.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <new>

namespace tessera::ui {

ChildList::~ChildList() {
    std::destroy_n(data_, size_);
    ::operator delete(data_);
}

void ChildList::reserve_one() {
    if (size_ < capacity_) {
        return;
    }
    const std::uint32_t grown = capacity_ == 0 ? 1U : capacity_ * 2U;
    auto* fresh = static_cast<value_type*>(::operator new(sizeof(value_type) * grown));
    std::uninitialized_move_n(data_, size_, fresh);
    std::destroy_n(data_, size_);
    ::operator delete(data_);
    data_ = fresh;
    capacity_ = grown;
}

void ChildList::push_back(value_type child) {
    reserve_one();
    ::new (static_cast<void*>(data_ + size_)) value_type(std::move(child));
    ++size_;
}

ChildList::const_iterator ChildList::insert(const_iterator pos, value_type child) {
    const std::size_t at = static_cast<std::size_t>(pos - data_);
    reserve_one();
    // Open a gap at `at`: construct the new last slot from the old last one, then shift the rest
    // up.
    if (at == size_) {
        ::new (static_cast<void*>(data_ + size_)) value_type(std::move(child));
    } else {
        ::new (static_cast<void*>(data_ + size_)) value_type(std::move(data_[size_ - 1]));
        std::move_backward(data_ + at, data_ + size_ - 1, data_ + size_);
        data_[at] = std::move(child);
    }
    ++size_;
    return data_ + at;
}

ChildList::value_type ChildList::take_at(std::size_t index) noexcept {
    value_type taken = std::move(data_[index]);
    erase(data_ + index);
    return taken;
}

ChildList::const_iterator ChildList::erase(const_iterator pos) noexcept {
    value_type* const at = data_ + (pos - data_);
    std::move(at + 1, data_ + size_, at);
    --size_;
    data_[size_].~value_type();
    return at;
}

} // namespace tessera::ui
