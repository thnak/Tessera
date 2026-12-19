// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <cstddef>
#include <initializer_list>
#include <utility>
#include <vector>

namespace tessera::ui::style {

// A short list that keeps its first `N` elements inside the object and only allocates past that.
// The class names of a node are one to three views almost always, and a `std::vector` of them cost
// one allocation per node on every style capture. Past `N` the whole list moves to a vector, so the
// elements are always one contiguous range. `T` must be default constructible and cheap to copy
// (a `std::string_view`).
template<class T, std::size_t N> class InlineList {
public:
    InlineList() = default;
    InlineList(std::initializer_list<T> items) {
        *this = items;
    }
    InlineList& operator=(std::initializer_list<T> items) {
        clear();
        reserve(items.size());
        for (const T& item : items) {
            push_back(item);
        }
        return *this;
    }

    InlineList& operator=(const std::vector<T>& items) {
        clear();
        reserve(items.size());
        for (const T& item : items) {
            push_back(item);
        }
        return *this;
    }

    void clear() {
        size_ = 0;
        heap_.clear();
    }
    void reserve(std::size_t count) {
        if (count > N) {
            heap_.reserve(count);
        }
    }
    void push_back(const T& value) {
        if (!spilled() && size_ < N) {
            inline_[size_++] = value;
            return;
        }
        if (!spilled()) {
            heap_.reserve(2 * N);
            heap_.assign(inline_.begin(), inline_.end()); // full: size_ == N
        }
        heap_.push_back(value);
        size_ = heap_.size();
    }

    template<class... Args> T& emplace_back(Args&&... args) {
        push_back(T(std::forward<Args>(args)...));
        return back_ref();
    }

    [[nodiscard]] std::size_t size() const noexcept {
        return size_;
    }
    [[nodiscard]] bool empty() const noexcept {
        return size_ == 0;
    }
    [[nodiscard]] const T* begin() const noexcept {
        return spilled() ? heap_.data() : inline_.data();
    }
    [[nodiscard]] const T* end() const noexcept {
        return begin() + size_;
    }
    [[nodiscard]] const T& front() const noexcept {
        return *begin();
    }
    [[nodiscard]] const T& back() const noexcept {
        return begin()[size_ - 1];
    }
    [[nodiscard]] const T& operator[](std::size_t index) const noexcept {
        return begin()[index];
    }

private:
    [[nodiscard]] T& back_ref() noexcept {
        return spilled() ? heap_.back() : inline_[size_ - 1];
    }
    [[nodiscard]] bool spilled() const noexcept {
        return !heap_.empty();
    }

    std::array<T, N> inline_{};
    std::vector<T> heap_;
    std::size_t size_ = 0;
};

} // namespace tessera::ui::style
