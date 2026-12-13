// SPDX-License-Identifier: MIT
//
// The parts of the RHI compute conformance (issue #684) that every backend shares: the expectations
// and the device check. A backend's test supplies the pipeline description (SPIR-V for Vulkan, an
// MSL shader id for Metal) and runs the same kernels against the same exact results.

#pragma once

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <exception>
#include <memory>
#include <vector>

namespace tessera::tests::compute_conformance {

using namespace tessera::rendering::rhi;

constexpr std::uint32_t kCount = 1000;
constexpr std::uint32_t kBins = 16;
constexpr std::uint32_t kScanCount = 200;
constexpr std::uint32_t kGroup = 256;

struct Push {
    std::uint32_t mode;
    std::uint32_t count;
};

inline bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "compute_conformance: " << message << "\n";
    }
    return condition;
}

template<typename F> bool throws(F&& call) {
    try {
        call();
    } catch (const std::exception&) {
        return true;
    }
    return false;
}

inline std::vector<std::uint32_t> read_words(const Buffer& buffer, std::size_t count) {
    std::vector<std::uint32_t> words(count);
    buffer.read(words.data(), count * sizeof(std::uint32_t));
    return words;
}

inline bool check_device(Device& device, const ComputePipelineDesc& desc) {
    const ComputeCapabilities caps = device.compute_capabilities();
    if (!expect(caps.max_workgroup_size_x >= kGroup && caps.max_workgroup_invocations >= kGroup &&
                    caps.max_workgroup_count >= 4 && caps.max_shared_memory_bytes >= 1024 &&
                    caps.indirect_dispatch && caps.buffer_atomics,
                "the device reports the capabilities the kernels need")) {
        return false;
    }

    std::vector<std::uint32_t> input(kCount);
    for (std::uint32_t i = 0; i < kCount; ++i) {
        input[i] = i;
    }
    std::vector<std::uint32_t> scan_input(kGroup);
    for (std::uint32_t i = 0; i < kGroup; ++i) {
        scan_input[i] = i + 1;
    }
    const auto in_buffer = device.create_buffer({kCount * 4, BufferUsage::Storage});
    in_buffer->write(input.data(), kCount * 4);
    const auto scan_in = device.create_buffer({kGroup * 4, BufferUsage::Storage});
    scan_in->write(scan_input.data(), kGroup * 4);
    BufferDesc gpu{kGroup * 4, BufferUsage::Storage};
    gpu.gpu_read_write = true;
    const auto args = device.create_buffer({12, BufferUsage::Storage, true});
    const auto hist = device.create_buffer({kBins * 4, BufferUsage::Storage, true});
    const auto scan_out = device.create_buffer(gpu);
    const auto args_back = device.create_buffer({12, BufferUsage::Readback});
    const auto hist_back = device.create_buffer({kBins * 4, BufferUsage::Readback});
    const auto scan_back = device.create_buffer({kGroup * 4, BufferUsage::Readback});

    // A pipeline owns its descriptor set, so each buffer pairing is its own pipeline object.
    const auto arg_pipe = device.create_compute_pipeline(desc);
    const auto hist_pipe = device.create_compute_pipeline(desc);
    const auto scan_pipe = device.create_compute_pipeline(desc);

    const auto list = device.create_command_list();
    const auto push = [&](std::uint32_t mode, std::uint32_t count) {
        const Push value{mode, count};
        list->compute_push_constants(&value, sizeof(value));
    };
    // 1. A one-invocation pass writes the dispatch size of the histogram: ceil(1000 / 256) groups.
    list->bind_compute_pipeline(*arg_pipe);
    list->bind_compute_buffer(0, *args);
    list->bind_compute_buffer(1, *in_buffer);
    push(0, (kCount + kGroup - 1) / kGroup);
    list->dispatch(1, 1, 1);
    // 2. Clear the histogram, then count with buffer atomics under that indirect dispatch.
    list->bind_compute_pipeline(*hist_pipe);
    list->bind_compute_buffer(0, *hist);
    list->bind_compute_buffer(1, *in_buffer);
    push(1, 0);
    list->dispatch(1, 1, 1);
    list->compute_barrier();
    push(2, kCount);
    list->dispatch_indirect(*args, 0);
    // 3. A shared-memory exclusive prefix sum in one workgroup.
    list->bind_compute_pipeline(*scan_pipe);
    list->bind_compute_buffer(0, *scan_out);
    list->bind_compute_buffer(1, *scan_in);
    push(3, kScanCount);
    list->dispatch(1, 1, 1);
    list->compute_barrier();
    list->copy_buffer(*args, *args_back, 12);
    list->copy_buffer(*hist, *hist_back, kBins * 4);
    list->copy_buffer(*scan_out, *scan_back, kGroup * 4);

    if (!expect(throws([&] { list->dispatch_indirect(*in_buffer, 2); }),
                "an unaligned offset throws") ||
        !expect(throws([&] { list->dispatch_indirect(*args, 4); }),
                "arguments past the end throw") ||
        !expect(throws([&] { list->dispatch_indirect(*args_back, 0); }),
                "a non-Storage buffer throws")) {
        return false;
    }
    list->submit();

    const auto arguments = read_words(*args_back, 3);
    if (!expect(arguments[0] == 4 && arguments[1] == 1 && arguments[2] == 1,
                "the first pass wrote the indirect arguments")) {
        return false;
    }
    const auto bins = read_words(*hist_back, kBins);
    for (std::uint32_t bin = 0; bin < kBins; ++bin) {
        const std::uint32_t want = kCount / kBins + (bin < kCount % kBins ? 1U : 0U);
        if (bins[bin] != want) {
            tessera::testing::err() << "compute_conformance: histogram bin " << bin << " is "
                                    << bins[bin] << ", expected " << want << "\n";
            return false;
        }
    }
    const auto sums = read_words(*scan_back, kScanCount);
    for (std::uint32_t i = 0; i < kScanCount; ++i) {
        const std::uint32_t want = i * (i + 1) / 2;
        if (sums[i] != want) {
            tessera::testing::err() << "compute_conformance: prefix sum " << i << " is " << sums[i]
                                    << ", expected " << want << "\n";
            return false;
        }
    }
    return true;
}

} // namespace tessera::tests::compute_conformance
