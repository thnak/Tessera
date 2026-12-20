// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::rendering::webgpu {

// WebGPU reports validation, out-of-memory and internal errors asynchronously, through error scopes
// the backend pushes around the work it wants to attribute. This is the bounded sink those scopes
// pop into: counters per kind plus the first few messages (the first error is the useful one; the
// rest are usually fallout). Pure C++ so the host build tests it; the Wasm half feeds it.
enum class GpuErrorKind : std::uint8_t { Validation, OutOfMemory, Internal, Unknown };

struct GpuErrorSummary {
    std::uint64_t validation = 0;
    std::uint64_t out_of_memory = 0;
    std::uint64_t internal = 0;
    std::uint64_t unknown = 0;

    [[nodiscard]] std::uint64_t total() const {
        return validation + out_of_memory + internal + unknown;
    }
};

class GpuErrorLog {
public:
    static constexpr std::size_t kMaxMessages = 8;
    static constexpr std::size_t kMaxMessageBytes = 512;

    // `context` names the operation the scope wrapped ("create_pipeline", "submit"). Messages past
    // kMaxMessages are counted but not kept; long messages are truncated.
    void record(GpuErrorKind kind, std::string_view context, std::string_view message);

    [[nodiscard]] GpuErrorSummary summary() const {
        return summary_;
    }
    [[nodiscard]] std::size_t message_count() const {
        return kept_;
    }
    // "context: message" for kept message `index`, in arrival order; empty when out of range.
    [[nodiscard]] std::string_view message(std::size_t index) const;
    void clear();

private:
    GpuErrorSummary summary_;
    std::array<std::string, kMaxMessages> messages_;
    std::size_t kept_ = 0;
};

} // namespace tessera::rendering::webgpu
