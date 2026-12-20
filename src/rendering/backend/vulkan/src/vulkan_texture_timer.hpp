// SPDX-License-Identifier: MIT
//
// Per-step `create_texture` timers (issue #697), split out of vulkan_device_internal.hpp so that
// header stays within its size budget. See TextureCreateTimings in vulkan_texture.cpp.

#pragma once

#include <atomic>
#include <cstdint>

namespace tessera::rendering::vulkan {

struct TextureTimer {
    std::atomic<std::uint64_t> calls{0};
    std::atomic<std::uint64_t> image_ns{0};
    std::atomic<std::uint64_t> image_ns_max{0};
    std::atomic<std::uint64_t> staging_write_ns{0};
    std::atomic<std::uint64_t> staging_write_ns_max{0};
    std::atomic<std::uint64_t> submit_ns{0};
    std::atomic<std::uint64_t> submit_ns_max{0};
    static void add(std::atomic<std::uint64_t>& total, std::atomic<std::uint64_t>& max,
                    std::uint64_t ns) noexcept {
        total.fetch_add(ns, std::memory_order_relaxed);
        std::uint64_t seen = max.load(std::memory_order_relaxed);
        while (ns > seen && !max.compare_exchange_weak(seen, ns, std::memory_order_relaxed)) {
        }
    }
};

} // namespace tessera::rendering::vulkan
