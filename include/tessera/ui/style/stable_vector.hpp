// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <vector>

namespace tessera::ui::style {

// An append-only sequence whose elements never move: elements live in fixed-size chunks, so a
// reference or pointer to one stays valid for the container's lifetime, like `std::deque`'s - but
// with chunks of `ChunkSize` elements instead of the 512 bytes libstdc++ uses. A deque of a
// 200-byte element holds two per chunk, which is one allocation per two elements; here it is one
// per `ChunkSize`. Only what the callers need: append, index, size.
template<class T, std::size_t ChunkSize> class StableVector {
public:
    StableVector() = default;
    StableVector(const StableVector&) = delete;
    StableVector& operator=(const StableVector&) = delete;
    StableVector(StableVector&&) noexcept = default;
    StableVector& operator=(StableVector&&) noexcept = default;

    T& emplace_back() {
        if (size_ == chunks_.size() * ChunkSize) {
            chunks_.push_back(std::make_unique<Chunk>());
        }
        T& slot = (*this)[size_];
        ++size_;
        return slot;
    }
    [[nodiscard]] T& back() {
        return (*this)[size_ - 1];
    }
    [[nodiscard]] T& operator[](std::size_t index) {
        return (*chunks_[index / ChunkSize])[index % ChunkSize];
    }
    [[nodiscard]] const T& operator[](std::size_t index) const {
        return (*chunks_[index / ChunkSize])[index % ChunkSize];
    }
    [[nodiscard]] std::size_t size() const noexcept {
        return size_;
    }

private:
    using Chunk = std::array<T, ChunkSize>;
    std::vector<std::unique_ptr<Chunk>> chunks_;
    std::size_t size_ = 0;
};

} // namespace tessera::ui::style
