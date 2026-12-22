// SPDX-License-Identifier: MIT
//
// The fence edges an external texture queues for the next submitted list that uses it (RHI 1.37,
// issue #1302). Shared by the backends, so Vulkan and D3D12 merge repeated pairs the same way.

#pragma once

#include <cstdint>
#include <optional>
#include <utility>

namespace tessera::rendering::rhi {

class ExternalFenceEdges {
public:
    struct Pending {
        std::optional<std::uint64_t> wait;
        std::optional<std::uint64_t> signal;
    };

    // A caller runs the pair once per quad, so one list can hold it several times. A value this
    // texture has only promised to signal is reached by that same list: waiting for it would block
    // the list on itself, and the wait already queued covers it.
    void acquire(std::uint64_t value) noexcept {
        acquired_ = value;
        if (!pending_.signal || value > *pending_.signal) {
            pending_.wait = value;
        }
    }
    // Returns the value the list signals, 0 without an acquire.
    [[nodiscard]] std::uint64_t release() noexcept {
        if (!acquired_) {
            return 0;
        }
        pending_.signal = *acquired_ + 1;
        return *pending_.signal;
    }
    // What the list being submitted carries; the edges are consumed.
    [[nodiscard]] Pending take() noexcept {
        return std::exchange(pending_, Pending{});
    }

private:
    Pending pending_;
    std::optional<std::uint64_t> acquired_;
};

} // namespace tessera::rendering::rhi
