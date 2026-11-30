// SPDX-License-Identifier: MIT

// An optional whose value lives on the heap: `std::optional<T>` semantics at the size of a pointer.
//
// `PaintData` carries a gradient (about 200 bytes) and a caret/selection decoration (about 110)
// that almost no node uses, and every text node paid for both inline: 12 000 text nodes were 6 MB
// of payload, most of it empty optionals. Boxing the rare payloads keeps the call sites as they were
// (`has_value`, `*`, `->`, assignment from a value or `std::nullopt`) and a copy is still a deep
// copy, so the value semantics `PaintData` relies on (copy, ==) are unchanged. Assigning to a
// present box reuses its allocation.

#pragma once

#include <memory>
#include <optional>
#include <utility>

namespace tessera::ui {

template <class T>
class BoxedOptional {
public:
    BoxedOptional() noexcept = default;
    BoxedOptional(std::nullopt_t) noexcept {}
    BoxedOptional(const T& value)
        : value_(std::make_unique<T>(value)) {}
    BoxedOptional(T&& value)
        : value_(std::make_unique<T>(std::move(value))) {}
    BoxedOptional(const std::optional<T>& value)
        : value_(value ? std::make_unique<T>(*value) : nullptr) {}
    BoxedOptional(const BoxedOptional& other)
        : value_(other.value_ ? std::make_unique<T>(*other.value_) : nullptr) {}
    BoxedOptional(BoxedOptional&&) noexcept = default;

    BoxedOptional& operator=(const BoxedOptional& other) {
        if (this != &other) {
            assign(other.value_.get());
        }
        return *this;
    }
    BoxedOptional& operator=(BoxedOptional&&) noexcept = default;
    BoxedOptional& operator=(std::nullopt_t) noexcept {
        value_.reset();
        return *this;
    }
    BoxedOptional& operator=(const T& value) {
        assign(&value);
        return *this;
    }
    BoxedOptional& operator=(T&& value) {
        if (value_) {
            *value_ = std::move(value);
        } else {
            value_ = std::make_unique<T>(std::move(value));
        }
        return *this;
    }

    [[nodiscard]] bool has_value() const noexcept {
        return value_ != nullptr;
    }
    explicit operator bool() const noexcept {
        return value_ != nullptr;
    }
    [[nodiscard]] T& operator*() noexcept {
        return *value_;
    }
    [[nodiscard]] const T& operator*() const noexcept {
        return *value_;
    }
    [[nodiscard]] T* operator->() noexcept {
        return value_.get();
    }
    [[nodiscard]] const T* operator->() const noexcept {
        return value_.get();
    }
    [[nodiscard]] T& value() {
        if (!value_) {
            throw std::bad_optional_access();
        }
        return *value_;
    }
    [[nodiscard]] const T& value() const {
        if (!value_) {
            throw std::bad_optional_access();
        }
        return *value_;
    }
    template <class U>
    [[nodiscard]] T value_or(U&& fallback) const {
        return value_ ? *value_ : static_cast<T>(std::forward<U>(fallback));
    }
    template <class... Args>
    T& emplace(Args&&... args) {
        value_ = std::make_unique<T>(std::forward<Args>(args)...);
        return *value_;
    }
    void reset() noexcept {
        value_.reset();
    }

    friend bool operator==(const BoxedOptional& lhs, const BoxedOptional& rhs) {
        if (lhs.has_value() != rhs.has_value()) {
            return false;
        }
        return !lhs.has_value() || *lhs.value_ == *rhs.value_;
    }

private:
    void assign(const T* source) {
        if (source == nullptr) {
            value_.reset();
        } else if (value_) {
            *value_ = *source;
        } else {
            value_ = std::make_unique<T>(*source);
        }
    }

    std::unique_ptr<T> value_;
};

} // namespace tessera::ui
