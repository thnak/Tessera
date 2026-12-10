// SPDX-License-Identifier: MIT

#include "tessera/ui/scene/child_list.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <new>
#include <vector>

namespace tessera::ui {

namespace {

// Tearing a scene down is a chain of destructors: a node's `ChildList` destroys its children, each
// of which destroys its own. Left alone that holds a few C++ frames per level of depth, so a chain
// a few hundred thousand deep exhausts the stack (issue #1487). Past `kInlineDestroyDepth` nested
// levels a list hands its children to a per-thread work list instead, and the outermost list
// drains it in a loop, so the stack stays bounded by the constant whatever the scene's depth.
// Real scenes never reach the cap, so they destroy as before and allocate nothing.
constexpr std::uint32_t kInlineDestroyDepth = 64;

// Trivially destructible thread-locals only: a node may be destroyed while a thread exits, after a
// non-trivial thread-local would be gone. The work list exists only while a deep teardown runs.
thread_local std::uint32_t t_depth = 0;
thread_local bool t_draining = false;
thread_local std::vector<ChildList::value_type>* t_deferred = nullptr;

} // namespace

ChildList::~ChildList() {
    if (size_ != 0) {
        if (t_depth >= kInlineDestroyDepth) {
            if (t_deferred == nullptr) {
                t_deferred = new std::vector<value_type>();
            }
            for (std::size_t i = 0; i < size_; ++i) {
                t_deferred->push_back(std::move(data_[i]));
            }
        } else {
            ++t_depth;
            std::destroy_n(data_, size_);
            --t_depth;
        }
        if (t_depth == 0 && !t_draining && t_deferred != nullptr) {
            t_draining = true;
            while (!t_deferred->empty()) {
                value_type next = std::move(t_deferred->back());
                t_deferred->pop_back();
                next.reset(); // may defer its own children again, at most kInlineDestroyDepth deep
            }
            delete t_deferred;
            t_deferred = nullptr;
            t_draining = false;
        }
    }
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
