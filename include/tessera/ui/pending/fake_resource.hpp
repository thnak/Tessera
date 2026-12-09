// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/pending/resource_view.hpp"

#include <cstdint>
#include <string_view>

namespace tessera::ui::pending {

// The fake resource of spike #661: one keyed record with the data store's status/epoch rules
// (docs/specs/async-data-v1.md sections 1 and 6), reduced to what the pending UI reads.
//
// It is deliberately not the data store: the store is a mutex-guarded, observer-driven cache with a
// completion queue, and a Suspense boundary needs none of that. What it *does* need is the two
// facts the store already keeps per key - "a fetch is in flight" and "the epoch a completion must
// still match" - which is why this type is the store's contract in miniature and not a second
// scheduler.
//
// Header-only and allocation-free: the evaluator (which links only the IR) and generated C++ (which
// links the scene) run this one implementation, so the differential test compares wiring rather
// than two copies of the same arithmetic.
class FakeResource {
public:
    // A key change or an explicit refresh. Bumps the epoch and marks a fetch in flight; the
    // published data, if any, is kept, which is what makes the status `Refreshing` rather than
    // `Loading`. Returns the new epoch, the value a completion must carry.
    constexpr std::uint64_t begin_fetch() noexcept {
        ++epoch_;
        loading_ = true;
        failed_ = false;
        error_ = {};
        return epoch_;
    }

    // A completion for `epoch`. False when it is stale (a newer fetch started) or when no fetch is
    // in flight: the caller drops it, exactly as `FetchHandle::resolve` returns false for a
    // superseded fetch.
    constexpr bool resolve(std::uint64_t epoch, int value) noexcept {
        if (!loading_ || epoch != epoch_) {
            return false;
        }
        value_ = value;
        number_ = static_cast<double>(value);
        text_ = {};
        value_ptr_ = nullptr;
        value_type_ = nullptr;
        has_data_ = true;
        loading_ = false;
        failed_ = false;
        error_ = {};
        return true;
    }

    // A completion that carries a float or a string (a typed resource of another scalar kind). The
    // text view must outlive the next publish; the fake never copies it.
    constexpr bool resolve_number(std::uint64_t epoch, double value) noexcept {
        if (!resolve(epoch, 0)) {
            return false;
        }
        number_ = value;
        return true;
    }
    constexpr bool resolve_text(std::uint64_t epoch, std::string_view value) noexcept {
        if (!resolve(epoch, 0)) {
            return false;
        }
        text_ = value;
        return true;
    }

    // A completion that carries a record, list or optional (issue #1525). The caller keeps
    // `value` alive until the next publish; the fake never copies it.
    template<typename T> bool resolve_value(std::uint64_t epoch, const T& value) noexcept {
        if (!resolve(epoch, 0)) {
            return false;
        }
        value_ptr_ = &value;
        value_type_ = value_token<T>();
        return true;
    }

    // A failed completion for `epoch`. The previous data is kept (async-data-v1 section 6), so a
    // failed refresh does not blank the screen. `message` is the `.error` text; like the scalar
    // text it is a view the caller keeps alive until the next fetch.
    constexpr bool fail(std::uint64_t epoch, std::string_view message = {}) noexcept {
        if (!loading_ || epoch != epoch_) {
            return false;
        }
        loading_ = false;
        failed_ = true;
        error_ = message;
        return true;
    }

    [[nodiscard]] constexpr std::uint64_t epoch() const noexcept {
        return epoch_;
    }
    [[nodiscard]] constexpr bool loading() const noexcept {
        return loading_;
    }
    [[nodiscard]] constexpr bool has_data() const noexcept {
        return has_data_;
    }
    [[nodiscard]] constexpr bool failed() const noexcept {
        return failed_;
    }
    [[nodiscard]] constexpr int value() const noexcept {
        return value_;
    }

    // The state a `ResourceView` reads.
    [[nodiscard]] constexpr ResourceState state() const noexcept {
        return ResourceState{epoch_, loading_, has_data_,  failed_,    number_,
                             text_,  error_,   value_ptr_, value_type_};
    }

    // A suspending read: a fetch is in flight and there is nothing to show yet.
    [[nodiscard]] constexpr bool suspends() const noexcept {
        return loading_ && !has_data_;
    }
    // Refreshing: a fetch is in flight and the previous data is still shown.
    [[nodiscard]] constexpr bool refreshing() const noexcept {
        return loading_ && has_data_;
    }

private:
    std::uint64_t epoch_ = 0;
    int value_ = 0;
    double number_ = 0.0;
    std::string_view text_{};
    std::string_view error_{};
    bool loading_ = false;
    bool has_data_ = false;
    bool failed_ = false;
    const void* value_ptr_ = nullptr;
    const void* value_type_ = nullptr;
};

} // namespace tessera::ui::pending
