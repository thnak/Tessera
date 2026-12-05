// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <span>

namespace tessera::ui {

// The owned children of a node, in order: a pointer, a count and a capacity, 16 bytes.
//
// It replaces `std::vector<std::unique_ptr<Node>>` for one reason: a vector is three words (24
// bytes in libstdc++ and libc++ and in MSVC Release, 32 in MSVC Debug), and the node's first cache
// line has to hold the tree links, the box, the dirty summaries and a pointer to the node's
// on-demand parts (docs/design/cache-lines.md section 10). A 32-bit count and capacity bound a node
// at 4 G children, far past anything a scene holds. The width no longer depends on the standard
// library, so the layout the node asserts is the same in every configuration.
//
// Read-only for everyone but `Node`: iteration, indexing and `size()` behave as they did on the
// vector, and the range converts to a `std::span`. Only `Node` adds and removes children, because
// those calls carry the dirty and journal bookkeeping.
class ChildList {
public:
    using value_type = std::unique_ptr<Node>;
    using const_iterator = const value_type*;
    using iterator = const_iterator;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;
    using reverse_iterator = const_reverse_iterator;
    using size_type = std::size_t;

    ChildList() noexcept = default;
    // Out of line: destroying the elements needs the complete `Node`.
    ~ChildList();
    ChildList(const ChildList&) = delete;
    ChildList& operator=(const ChildList&) = delete;

    [[nodiscard]] std::size_t size() const noexcept {
        return size_;
    }
    [[nodiscard]] bool empty() const noexcept {
        return size_ == 0;
    }
    [[nodiscard]] const value_type* data() const noexcept {
        return data_;
    }
    [[nodiscard]] const_iterator begin() const noexcept {
        return data_;
    }
    [[nodiscard]] const_iterator end() const noexcept {
        return data_ + size_;
    }
    [[nodiscard]] const_iterator cbegin() const noexcept {
        return begin();
    }
    [[nodiscard]] const_iterator cend() const noexcept {
        return end();
    }
    [[nodiscard]] const_reverse_iterator rbegin() const noexcept {
        return const_reverse_iterator(end());
    }
    [[nodiscard]] const_reverse_iterator rend() const noexcept {
        return const_reverse_iterator(begin());
    }
    [[nodiscard]] const value_type& operator[](std::size_t index) const noexcept {
        return data_[index];
    }
    [[nodiscard]] const value_type& front() const noexcept {
        return data_[0];
    }
    [[nodiscard]] const value_type& back() const noexcept {
        return data_[size_ - 1];
    }
    operator std::span<const value_type>() const noexcept { // NOLINT(google-explicit-constructor)
        return {data_, size_};
    }

private:
    friend class Node;

    // Append, insert before `pos` and erase `pos`; the returned iterator is the new element or the
    // one after the erased. Growth doubles from one slot, as the vector did.
    void push_back(value_type child);
    const_iterator insert(const_iterator pos, value_type child);
    const_iterator erase(const_iterator pos) noexcept;
    // Moves the child at `index` out and closes the gap.
    [[nodiscard]] value_type take_at(std::size_t index) noexcept;
    void reserve_one();

    value_type* data_ = nullptr;
    std::uint32_t size_ = 0;
    std::uint32_t capacity_ = 0;
};

static_assert(sizeof(ChildList) == 2 * sizeof(void*) || sizeof(void*) != 8,
              "a child list is a pointer and two 32-bit words on a 64-bit target");

} // namespace tessera::ui
