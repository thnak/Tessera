// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/dirty_mask.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <type_traits>
#include <utility>

// React's state semantics for generated components (ADR-153, docs/specs/state-updates-v1.md).
//
// A component's state field always holds the value of the last render. While a batch is open,
// `set_state` stores the new value aside and the field keeps its old one, so every read in a
// handler is the render-time value; when the outermost batch ends, the pending values move into
// the fields and their dirty bits are raised. `pending_state` is the read of a functional updater
// (`setN(v => v + 1)`): the latest value set in the batch. Outside a batch a set applies at once.
//
// The pending values live in one arena per thread, so a component pays no memory for this and a
// repeated batch allocates nothing.
namespace tessera::ui {

// An open batch, nested freely: event dispatch opens one for all handlers of an event, and a
// generated handler opens its own for the callers that are not a dispatch (timers, effects).
class StateBatch {
public:
    StateBatch() noexcept;
    // The outermost batch commits, then runs the `after_commit` hooks, which may throw. While an
    // exception unwinds, the values still commit (as in React) and the hooks are dropped.
    ~StateBatch() noexcept(false);

    StateBatch(const StateBatch&) = delete;
    StateBatch& operator=(const StateBatch&) = delete;

private:
    int exceptions_;
};

[[nodiscard]] bool state_batch_open() noexcept;

// Runs `hook(context)` once after the open batch committed, or at once when none is open. A pair
// that is already waiting is not added again. For work that reads the new values: effects,
// resource keys.
using StateHook = void (*)(void* context);
void after_commit(void* context, StateHook hook);

// `after_commit` for a member function without arguments.
template<auto Method, typename Owner> void after_commit_call(Owner* owner) {
    after_commit(owner, [](void* context) { (static_cast<Owner*>(context)->*Method)(); });
}

// Drops the pending writes and hooks whose cell or context lies in `[begin, begin + bytes)`: a
// component that is destroyed while a batch is open.
void forget_state(const void* begin, std::size_t bytes) noexcept;

namespace detail {

// Moves `*value` into `*cell` (null: drop it) and destroys `*value`.
using StateCommit = void (*)(void* cell, void* value) noexcept;

struct PendingSlot {
    void* value;
    std::uint64_t* bits; // as many words as the cell's dirty mask
    bool fresh;          // `value` is raw storage the caller must construct in
};

[[nodiscard]] void* find_pending(const void* cell) noexcept;
[[nodiscard]] PendingSlot pending_slot(void* cell, std::size_t size, std::size_t align,
                                       StateCommit commit, std::span<std::uint64_t> dirty);

template<typename T> void commit_state(void* cell, void* value) noexcept {
    T* const pending = static_cast<T*>(value);
    if (cell != nullptr) {
        *static_cast<T*>(cell) = std::move(*pending);
    }
    std::destroy_at(pending);
}

// The store of a number, bool or enum cell: one function for all of them, because generated code
// sets such cells everywhere.
void store_scalar(void* cell, const void* value, std::size_t size, std::span<std::uint64_t> dirty,
                  const std::uint64_t* bits);
void store_scalar(void* cell, const void* value, std::size_t size, std::span<std::uint64_t> dirty,
                  std::size_t bit);

template<typename T>
inline constexpr bool kScalarCell = std::is_scalar_v<T> && sizeof(T) <= sizeof(std::uint64_t);

// On the value type only, so components that differ in their mask size share the code.
template<typename T>
void store_state(T& cell, T&& value, std::span<std::uint64_t> dirty, const std::uint64_t* bits) {
    std::uint64_t* raised = dirty.data();
    if (state_batch_open()) {
        const PendingSlot slot =
            pending_slot(&cell, sizeof(T), alignof(T), &commit_state<T>, dirty);
        if (slot.fresh) {
            ::new (slot.value) T(std::move(value));
        } else {
            *static_cast<T*>(slot.value) = std::move(value);
        }
        raised = slot.bits;
    } else {
        cell = std::move(value);
    }
    for (std::size_t i = 0; i < dirty.size(); ++i) {
        raised[i] |= bits[i];
    }
}

} // namespace detail

// The state setter of generated code. `bits` are the dirty bits the write raises; they are raised
// even for an equal value, so a controlled input snaps back (ADR-056).
template<typename T, std::size_t Bits>
void set_state(T& cell, std::type_identity_t<T> value, DirtyMask<Bits>& dirty,
               const DirtyMask<Bits>& bits) {
    if constexpr (detail::kScalarCell<T>) {
        detail::store_scalar(&cell, &value, sizeof(T), dirty.words(), bits.words().data());
    } else {
        detail::store_state(cell, std::move(value), dirty.words(), bits.words().data());
    }
}

template<typename T, std::size_t Bits>
void set_state(T& cell, std::type_identity_t<T> value, DirtyMask<Bits>& dirty, std::size_t bit) {
    if constexpr (detail::kScalarCell<T>) {
        detail::store_scalar(&cell, &value, sizeof(T), dirty.words(), bit);
    } else {
        set_state(cell, std::move(value), dirty, DirtyMask<Bits>::of({bit}));
    }
}

// The latest value of `cell`: what a functional updater and a reducer receive. The reference is
// valid until the next set of the same cell or the end of the batch.
template<typename T> [[nodiscard]] const T& pending_state(const T& cell) noexcept {
    const void* const pending = detail::find_pending(&cell);
    return pending != nullptr ? *static_cast<const T*>(pending) : cell;
}

// The setter developer C++ calls (`set_count(3)`): a plain assignment, visible to the next read,
// that also replaces a pending write. False when the value is unchanged.
template<typename T, std::size_t Bits>
[[nodiscard]] bool assign_state(T& cell, std::type_identity_t<T> value, DirtyMask<Bits>& dirty,
                                std::size_t bit) {
    forget_state(&cell, sizeof(T));
    if (cell == value) {
        return false;
    }
    cell = std::move(value);
    dirty.set(bit);
    return true;
}

} // namespace tessera::ui
