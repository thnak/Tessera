// SPDX-License-Identifier: MIT
//
// Shared harness for the gradient GPU checks (gradient_gpu_tests.cpp plus its split-out
// case files). One primary type per file: the declarations below are the seam; the
// definitions stay in gradient_gpu_tests.cpp.

#pragma once

#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/gpu/gradient_math.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <functional>
#include <memory>
#include <vector>

namespace gradient_gpu_checks {

namespace rhi = tessera::rendering::rhi;
namespace gradient = tessera::rendering::gpu::gradient;
using tessera::rendering::gpu::Batched2DConfig;
using tessera::rendering::gpu::Batched2DRenderer;

struct Harness {
    std::unique_ptr<rhi::Device> device;
    std::unique_ptr<rhi::Pipeline> pipeline;
    std::unique_ptr<rhi::Texture> white;
};

struct Frame {
    std::vector<std::uint8_t> pixels;
    std::uint32_t quads = 0;
    std::uint32_t fallbacks = 0;
    std::uint32_t draw_calls = 0;
    std::uint32_t vertices = 0;
};

bool expect(bool condition, const char* message);
rhi::RenderTargetDesc target_desc();
std::array<int, 3> pixel_at(const std::vector<std::uint8_t>& pixels, std::uint32_t x,
                            std::uint32_t y);
Frame render(Harness& harness, const std::function<void(Batched2DRenderer&)>& draw);

constexpr std::uint32_t kSize = 64;
constexpr int kTolerance = 2; // out of 255

constexpr rhi::Color kRed{1.0f, 0.0f, 0.0f, 1.0f};
constexpr rhi::Color kGreen{0.0f, 1.0f, 0.0f, 1.0f};
constexpr rhi::Color kBlue{0.0f, 0.0f, 1.0f, 1.0f};
constexpr rhi::Color kYellow{1.0f, 1.0f, 0.0f, 1.0f};
constexpr rhi::Rect kBox{8.0f, 8.0f, 48.0f, 48.0f};

bool kind_matches_twin(Harness& harness, const char* name, const gradient::Fill& fill);

bool every_kind(Harness& harness);

bool batches_into_one_draw(Harness& harness);
bool table_limit_falls_back(Harness& harness);
bool frames_in_flight(Harness& harness);

bool follows_a_transform(Harness& harness);
bool rounded_clip_and_flat_opacity(Harness& harness);

} // namespace gradient_gpu_checks
