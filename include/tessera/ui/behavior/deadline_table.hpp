// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <cstddef>
#include <limits>

// The small fixed-capacity table behind `Services::DeadlineSink` (issue #1890): each attached
// behavior that owns a runtime-clock deadline registers its next absolute instant here, keyed by
// its stable address, and the host takes the minimum to join its idle park. Registration and
// updates allocate nothing; a full table drops the extra deadline (the behavior still ticks on the
// next frame, only its idle wake is coarser).
namespace tessera::ui::behavior {

class DeadlineTable {
public:
    static constexpr std::size_t kCapacity = 16;

    // `at_s` finite and positive: arms/replaces the owner's deadline. Inf or a non-finite value:
    // disarms. `request` is the signature `Services::DeadlineSink::RequestFn` expects.
    static void request_from_sink(void* context, const void* owner, double at_s) {
        static_cast<DeadlineTable*>(context)->request(owner, at_s);
    }

    void request(const void* owner, double at_s) {
        if (owner == nullptr) {
            return;
        }
        const bool armed = at_s < std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < count_; ++i) {
            if (entries_[i].owner != owner) {
                continue;
            }
            if (!armed) {
                remove_at(i);
            } else {
                entries_[i].at_s = at_s;
            }
            return;
        }
        if (!armed || count_ >= kCapacity) {
            return;
        }
        entries_[count_++] = Entry{owner, at_s};
    }

    // The earliest armed deadline, or infinity when nothing is armed.
    [[nodiscard]] double next_deadline_s() const noexcept {
        double next = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < count_; ++i) {
            if (entries_[i].at_s < next) {
                next = entries_[i].at_s;
            }
        }
        return next;
    }

    void clear() noexcept {
        entries_ = {};
        count_ = 0;
    }

    [[nodiscard]] std::size_t size() const noexcept {
        return count_;
    }

private:
    struct Entry {
        const void* owner = nullptr;
        double at_s = 0.0;
    };

    void remove_at(std::size_t index) noexcept {
        for (std::size_t i = index + 1; i < count_; ++i) {
            entries_[i - 1] = entries_[i];
        }
        --count_;
        entries_[count_] = Entry{};
    }

    std::array<Entry, kCapacity> entries_{};
    std::size_t count_ = 0;
};

} // namespace tessera::ui::behavior
