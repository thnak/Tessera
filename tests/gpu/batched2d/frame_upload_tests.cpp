// SPDX-License-Identifier: MIT
//
// The frame path on Vulkan (#1837): producer -> FrameSource -> TextureSink (copy on a worker
// thread) -> texture, read back through the pipeline. Byte-exact for padded and tightly pitched
// sources, over a sequence of frames that reuses the staging ring, without waiting on the GPU
// inside the sink. Skips without a Vulkan device.

#include "tessera/frames/texture_sink.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
namespace gpu = tessera::rendering::gpu;
namespace frames = tessera::frames;

// Not a multiple of 64, so the staging pitch is padded and rows are copied one by one.
constexpr std::uint32_t kWidth = 100;
constexpr std::uint32_t kHeight = 24;

[[nodiscard]] bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "frame_upload: " << message << "\n";
    }
    return condition;
}

// Draws `texture` 1:1 into a kWidth x kHeight target and returns the readback.
[[nodiscard]] std::vector<std::uint8_t> read_back(rhi::Device& device, rhi::Texture& texture) {
    rhi::RenderTargetDesc target_desc;
    target_desc.extent = {kWidth, kHeight};
    target_desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    target_desc.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};
    auto target = device.create_render_target(target_desc);

    auto pipeline_desc = tessera::rendering::vulkan::batched2d_pipeline_desc();
    pipeline_desc.color_format = target_desc.format;
    auto pipeline = device.create_pipeline(pipeline_desc);

    const std::array<std::uint8_t, 4> white_pixel = {255, 255, 255, 255};
    rhi::TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.pixels = white_pixel.data();
    white_desc.row_pitch = 4;
    auto white = device.create_texture(white_desc);

    gpu::Batched2DRenderer renderer(device, *pipeline, *white);
    auto commands = device.create_command_list();
    renderer.begin(*commands, *target, target_desc);
    renderer.push_texture({0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight)},
                          texture, {0.0f, 0.0f, 1.0f, 1.0f}, rhi::rgba8(255, 255, 255));
    renderer.end();
    commands->submit();
    device.wait_idle();

    const std::size_t bytes = static_cast<std::size_t>(kWidth) * kHeight * 4U;
    auto readback = device.create_buffer({bytes, rhi::BufferUsage::Readback});
    auto copy = device.create_command_list();
    copy->copy_target_to_buffer(*target, *readback);
    copy->submit();
    device.wait_idle();
    std::vector<std::uint8_t> pixels(bytes);
    readback->read(pixels.data(), pixels.size());
    return pixels;
}


struct Worker {
    std::vector<std::thread> threads;
    static bool post(void* self, void (*job)(void*) noexcept, void* argument) {
        static_cast<Worker*>(self)->threads.emplace_back(job, argument);
        return true;
    }
    ~Worker() {
        for (std::thread& thread : threads) {
            thread.join();
        }
    }
};

bool check(rhi::Device& device) {
    frames::ImagePool pool(3, static_cast<std::size_t>(kWidth) * kHeight * 4U);
    frames::FrameSource source;
    Worker worker;
    frames::TextureSinkConfig config;
    config.filter = rhi::Filter::Nearest;
    config.upload.dispatch = &Worker::post;
    config.upload.dispatch_context = &worker;
    frames::TextureSink sink(device, source, config);
    bool ok = true;
    std::size_t staging = 0;
    for (std::uint32_t sequence = 1; sequence <= 8 && ok; ++sequence) {
        auto writer = pool.acquire({kWidth, kHeight, 0, frames::PixelFormat::Rgba8}, {sequence});
        if (!expect(writer.has_value(), "the pool has a free slot each frame")) {
            return false;
        }
        std::vector<std::uint8_t> expected(writer->pixels().size());
        for (std::size_t i = 0; i < expected.size(); ++i) {
            expected[i] = i % 4U == 3U ? std::uint8_t{255}
                                       : static_cast<std::uint8_t>((i * 7U) + (sequence * 31U));
            writer->pixels()[i] = expected[i];
        }
        source.publish(std::move(*writer).publish());
        bool updated = false;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while ((!updated || sink.busy()) && std::chrono::steady_clock::now() < deadline) {
            updated = sink.pump(0.0) || updated;
            std::this_thread::yield();
        }
        ok = expect(updated && !sink.busy(), "the frame reaches the texture") && ok;
        ok = ok && expect(read_back(device, *const_cast<rhi::Texture*>(sink.texture())) == expected,
                          "the texture holds frame " + std::to_string(sequence));
        if (sequence == 2) {
            staging = sink.stats().upload.staging_bytes;
        }
    }
    ok = expect(sink.stats().upload.staging_bytes == staging, "the ring is reused") && ok;
    return expect(sink.stats().upload.frames == 8 && pool.outstanding() == 0, "counts") && ok;
}

} // namespace

int main() {
    rhi::DeviceDesc device_desc;
    device_desc.backend = rhi::Backend::Vulkan;
    device_desc.validation = true;
    std::unique_ptr<rhi::Device> device;
    try {
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "frame_upload: skipped (Vulkan device unavailable: "
                                << error.what() << ")\n";
        return 0;
    }
    try {
        if (!check(*device)) {
            return 1;
        }
        device->wait_idle();
    } catch (const std::exception& error) {
        tessera::testing::err() << "frame_upload: unexpected exception: " << error.what() << "\n";
        return 3;
    }
    tessera::testing::out() << "frame_upload: ok\n";
    return 0;
}
