// SPDX-License-Identifier: MIT

#pragma once

#include <memory>
#include <utility>

namespace tessera::ui::layout {

// An owning pointer with value semantics: copying copies the pointee. It lets a record keep a
// rarely used payload behind eight bytes (a null pointer for the common case) without losing the
// copyability the record had when the payload was inline.
template<class T> class CopyPtr {
public:
    CopyPtr() = default;
    CopyPtr(const CopyPtr& other)
        : pointee_(other.pointee_ ? std::make_unique<T>(*other.pointee_) : nullptr) {}
    CopyPtr(CopyPtr&&) noexcept = default;
    CopyPtr& operator=(const CopyPtr& other) {
        if (this != &other) {
            pointee_ = other.pointee_ ? std::make_unique<T>(*other.pointee_) : nullptr;
        }
        return *this;
    }
    CopyPtr& operator=(CopyPtr&&) noexcept = default;

    [[nodiscard]] const T* get() const noexcept {
        return pointee_.get();
    }
    [[nodiscard]] T* get() noexcept {
        return pointee_.get();
    }
    // The pointee, created on first use.
    [[nodiscard]] T& ensure() {
        if (!pointee_) {
            pointee_ = std::make_unique<T>();
        }
        return *pointee_;
    }
    void reset() noexcept {
        pointee_.reset();
    }
    [[nodiscard]] explicit operator bool() const noexcept {
        return pointee_ != nullptr;
    }

private:
    std::unique_ptr<T> pointee_;
};

} // namespace tessera::ui::layout
