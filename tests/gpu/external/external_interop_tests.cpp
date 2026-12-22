// SPDX-License-Identifier: MIT
//
// External texture import on real Windows devices (issue #1302): a D3D11 producer's BGRA and NV12
// textures drawn by Batched2DRenderer on Vulkan and D3D12, read back against a CPU conversion, and
// the shared-fence handshake in both directions. Offscreen only. It asserts pixels within a
// tolerance and never writes a golden, because this is a real GPU.

#include "d3d11_producer.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/external_texture_source.hpp"
#include "tessera/ui/paint/texture_draw.hpp"
#include "yuv_reference.hpp"
#if defined(TESSERA_TEST_HAS_D3D12)
#include "tessera/rendering/d3d12/d3d12_device.hpp"
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace tessera::rendering;
using namespace tessera::testing::external;

constexpr rhi::Extent2D kExtent{64, 48};
constexpr rhi::Rect kWhole{0.0f, 0.0f, 1.0f, 1.0f};
constexpr rhi::Color kWhite{1.0f, 1.0f, 1.0f, 1.0f};
constexpr std::uint64_t kTimeoutMs = 5000;
constexpr std::uint64_t kUnblock = 1000;

int failures = 0;
std::string backend_name;

bool expect(bool condition, const std::string& what) {
    if (!condition) {
        tessera::testing::err() << "external_interop: FAIL " << backend_name << ": " << what
                                << "\n";
        ++failures;
    }
    return condition;
}

// One backend under test with the renderer the app draws with.
struct Consumer {
    std::unique_ptr<rhi::Device> device;
    rhi::ExternalTextureCaps caps;
    std::unique_ptr<rhi::Pipeline> pipeline;
    std::unique_ptr<rhi::Pipeline> nv12_pipeline;
    std::unique_ptr<rhi::Texture> white;
    std::unique_ptr<gpu::Batched2DRenderer> renderer;

    explicit Consumer(std::unique_ptr<rhi::Device> made)
        : device(std::move(made)),
          caps(device->external_texture_caps()) {
        rhi::PipelineDesc desc = vulkan::batched2d_pipeline_desc();
        desc.second_sampled = desc.second_sampled && device->supports_second_sampled_target();
        pipeline = device->create_pipeline(desc);
        const std::uint32_t texel = 0xFFFFFFFFu;
        rhi::TextureDesc white_desc;
        white_desc.extent = {1, 1};
        white_desc.pixels = &texel;
        white = device->create_texture(white_desc);
        gpu::Batched2DConfig config;
        config.golden_mode = true;
        renderer = std::make_unique<gpu::Batched2DRenderer>(*device, *pipeline, *white, config);
        if (caps.nv12_sampling) {
            nv12_pipeline = device->create_pipeline(vulkan::batched2d_nv12_pipeline_desc());
            renderer->set_nv12_pipeline(nv12_pipeline.get());
        }
    }
    // What a decoder needs: its adapter, both formats and the fence.
    [[nodiscard]] bool usable() const {
        return caps.d3d11_texture && caps.bgra8 && caps.nv12 && caps.nv12_sampling &&
               caps.fence_sync && caps.adapter_luid != 0;
    }
};

// One recorded frame: red rect, the texture over the whole target, a green corner on top, so the
// batches around the external quad are checked for restored state too.
struct Shot {
    std::unique_ptr<rhi::RenderTarget> target;
    std::unique_ptr<rhi::Buffer> readback;
    std::unique_ptr<rhi::CommandList> list;

    [[nodiscard]] std::vector<std::uint8_t> pixels() const {
        std::vector<std::uint8_t> out(readback->size());
        readback->read(out.data(), out.size());
        return out;
    }
};

Shot record(Consumer& consumer, const rhi::ExternalTexture& texture, rhi::Extent2D extent = kExtent,
            const rhi::Rect& uv = kWhole, gpu::QuarterTurn turn = gpu::QuarterTurn::None) {
    Shot shot;
    rhi::RenderTargetDesc desc;
    desc.extent = extent;
    shot.target = consumer.device->create_render_target(desc);
    shot.readback = consumer.device->create_buffer(
        {static_cast<std::size_t>(extent.width) * extent.height * 4, rhi::BufferUsage::Readback});
    shot.list = consumer.device->create_command_list();
    const rhi::Rect all{0.0f, 0.0f, static_cast<float>(extent.width),
                        static_cast<float>(extent.height)};
    consumer.renderer->begin(*shot.list, *shot.target, desc);
    consumer.renderer->push_rect(all, {1.0f, 0.0f, 0.0f, 1.0f});
    expect(consumer.renderer->push_external_texture(all, texture, uv, kWhite, turn),
           "the quad records");
    consumer.renderer->push_rect({0.0f, 0.0f, 2.0f, 2.0f}, {0.0f, 1.0f, 0.0f, 1.0f});
    consumer.renderer->end();
    shot.list->copy_target_to_buffer(*shot.target, *shot.readback);
    return shot;
}

Rgb pixel(const std::vector<std::uint8_t>& image, std::uint32_t x, std::uint32_t y) {
    const std::size_t at = (static_cast<std::size_t>(y) * kExtent.width + x) * 4;
    return {image[at], image[at + 1], image[at + 2]};
}

// The largest channel difference to the CPU conversion, without the corner record() draws over.
int worst_nv12(const std::vector<std::uint8_t>& image, const Nv12Frame& frame,
               rhi::YuvColorInfo info) {
    int worst = 0;
    for (std::uint32_t y = 0; y < frame.height; ++y) {
        for (std::uint32_t x = 0; x < frame.width; ++x) {
            if (x < 2 && y < 2) {
                continue;
            }
            worst = std::max(worst, pixel_error(pixel(image, x, y), frame, x, y, info));
        }
    }
    return worst;
}

void test_bgra(Consumer& consumer) {
    auto producer = D3d11Producer::create(consumer.caps.adapter_luid,
                                          rhi::ExternalTextureFormat::Bgra8Unorm, kExtent);
    if (!expect(producer != nullptr, "BGRA producer")) {
        return;
    }
    std::vector<std::uint8_t> texels;
    for (std::uint32_t y = 0; y < kExtent.height; ++y) {
        for (std::uint32_t x = 0; x < kExtent.width; ++x) {
            texels.insert(texels.end(),
                          {static_cast<std::uint8_t>(x * 4), static_cast<std::uint8_t>(y * 5),
                           static_cast<std::uint8_t>(255 - x * 3), 255});
        }
    }
    producer->write_bgra(texels);
    producer->signal(1);
    auto imported = consumer.device->import_external_texture(producer->desc());
    if (!expect(imported.has_value(), "BGRA import")) {
        return;
    }
    Shot shot = record(consumer, **imported);
    (*imported)->acquire(1);
    expect((*imported)->release() == 2, "release returns the acquired value plus one");
    shot.list->submit();
    const std::vector<std::uint8_t> image = shot.pixels();
    int worst = 0;
    for (std::uint32_t y = 0; y < kExtent.height; ++y) {
        for (std::uint32_t x = 0; x < kExtent.width; ++x) {
            if (x < 2 && y < 2) {
                continue;
            }
            const Rgb got = pixel(image, x, y);
            const std::size_t at = (static_cast<std::size_t>(y) * kExtent.width + x) * 4;
            worst = std::max({worst, std::abs(got[0] - texels[at + 2]),
                              std::abs(got[1] - texels[at + 1]), std::abs(got[2] - texels[at])});
        }
    }
    expect(worst <= 1, "BGRA pixels are off by " + std::to_string(worst));
    expect(pixel(image, 0, 0) == Rgb{0, 255, 0}, "the quad after the texture draws normally");
    tessera::testing::out() << "external_interop: " << backend_name << " BGRA worst " << worst
                            << "\n";
}

void test_nv12(Consumer& consumer) {
    for (const rhi::YuvColorInfo info : kColorInfos) {
        auto producer = D3d11Producer::create(consumer.caps.adapter_luid,
                                              rhi::ExternalTextureFormat::Nv12, kExtent);
        if (!expect(producer != nullptr, "NV12 producer")) {
            return;
        }
        const Nv12Frame frame = nv12_pattern(kExtent.width, kExtent.height, 1);
        producer->write(frame);
        producer->signal(1);
        auto imported = consumer.device->import_external_texture(producer->desc(info));
        if (!expect(imported.has_value(), "NV12 import")) {
            return;
        }
        Shot shot = record(consumer, **imported);
        (*imported)->acquire(1);
        shot.list->submit();
        const int worst = worst_nv12(shot.pixels(), frame, info);
        const std::string label = "NV12 " + color_label(info);
        expect(worst <= 2, label + " is off by " + std::to_string(worst));
        expect(pixel(shot.pixels(), 0, 0) == Rgb{0, 255, 0}, label + ": the next quad is intact");
        tessera::testing::out() << "external_interop: " << backend_name << " " << label << " worst "
                                << worst << "\n";
    }
}

// Lets every pending wait finish when a test leaves early, or the device teardown would hang on it.
struct FenceGuard {
    D3d11Producer& producer;
    ~FenceGuard() {
        try {
            producer.open_gate();
            producer.signal(kUnblock);
        } catch (const std::exception& error) {
            tessera::testing::err() << "external_interop: unblock: " << error.what() << "\n";
        }
    }
};

// The fence in both directions. Frame N is published while the producer's queue is still held in
// front of it, so the renderer's list must not finish until the gate opens. The producer's next
// write waits for the N+1 the renderer releases, so the first shot can never show the second frame.
void test_fence(Consumer& consumer) {
    auto producer = D3d11Producer::create(consumer.caps.adapter_luid,
                                          rhi::ExternalTextureFormat::Nv12, kExtent);
    if (!expect(producer != nullptr, "fence producer")) {
        return;
    }
    const Nv12Frame stale = nv12_pattern(kExtent.width, kExtent.height, 7);
    const Nv12Frame first = nv12_pattern(kExtent.width, kExtent.height, 2);
    const Nv12Frame second = nv12_pattern(kExtent.width, kExtent.height, 3);
    producer->write(stale);
    producer->signal(1);
    auto imported = consumer.device->import_external_texture(producer->desc());
    if (!expect(imported.has_value(), "fence import")) {
        return;
    }

    constexpr std::uint64_t kFirst = 2;
    Shot shot = record(consumer, **imported);
    const FenceGuard guard{*producer};
    producer->hold();
    producer->write(first);
    producer->signal(kFirst);
    (*imported)->acquire(kFirst);
    const std::uint64_t released = (*imported)->release();
    expect(released == kFirst + 1, "release returns N+1");
    shot.list->submit_async();
    // Queued at once behind the renderer's release: the overwrite must not reach the first shot.
    producer->wait(released);
    producer->write(second);
    producer->signal(released + 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    expect(!shot.list->is_complete(), "the list waits for frame N");
    expect(producer->completed() < kFirst, "nothing signalled N yet");
    producer->open_gate();
    if (!expect(shot.list->wait(kTimeoutMs), "the list finishes once N is signalled")) {
        return;
    }
    expect(worst_nv12(shot.pixels(), first, {}) <= 2, "the first shot shows frame N");

    Shot next = record(consumer, **imported);
    (*imported)->acquire(released + 1);
    const std::uint64_t last = (*imported)->release();
    // A picture shown again repeats the pair with the released value, in a second list.
    next.list->submit_async();
    Shot again = record(consumer, **imported);
    (*imported)->acquire(last);
    const std::uint64_t final_value = (*imported)->release();
    again.list->submit_async();
    // Dropping the import with both lists in flight is legal once they are submitted.
    imported->reset();
    expect(next.list->wait(kTimeoutMs) && again.list->wait(kTimeoutMs), "both lists finish");
    expect(worst_nv12(next.pixels(), second, {}) <= 2, "the second shot shows frame N+1");
    expect(worst_nv12(again.pixels(), second, {}) <= 2, "a repeated picture is unchanged");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (producer->completed() < final_value && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    expect(producer->completed() == final_value, "the producer sees the last release");
}

// The window's sink with a source that runs the fence pair per quad, like a `Video` surface: one
// list shows the same picture twice, which must not make it wait for its own signal.
class TwiceSource final : public tessera::ui::paint::ExternalTextureSource {
public:
    explicit TwiceSource(rhi::ExternalTexture& texture)
        : texture_(texture) {}
    [[nodiscard]] rhi::ExternalTexture* external_texture() noexcept override {
        return &texture_;
    }
    void external_texture_sampled() noexcept override {
        texture_.acquire(sync);
        sync = texture_.release();
    }
    std::uint64_t sync = 1;

private:
    rhi::ExternalTexture& texture_;
};

void test_sink_twice(Consumer& consumer) {
    auto producer = D3d11Producer::create(consumer.caps.adapter_luid,
                                          rhi::ExternalTextureFormat::Nv12, kExtent);
    if (!expect(producer != nullptr, "sink producer")) {
        return;
    }
    const Nv12Frame frame = nv12_pattern(kExtent.width, kExtent.height, 4);
    producer->write(frame);
    producer->signal(1);
    auto imported = consumer.device->import_external_texture(producer->desc());
    if (!expect(imported.has_value(), "sink import")) {
        return;
    }
    rhi::RenderTargetDesc desc;
    desc.extent = kExtent;
    Shot shot;
    shot.target = consumer.device->create_render_target(desc);
    shot.readback = consumer.device->create_buffer(
        {static_cast<std::size_t>(kExtent.width) * kExtent.height * 4, rhi::BufferUsage::Readback});
    shot.list = consumer.device->create_command_list();
    const FenceGuard guard{*producer};
    TwiceSource source(**imported);
    tessera::ui::paint::Batched2DSink sink(*consumer.renderer);
    tessera::ui::paint::TextureDraw draw;
    draw.rect = {0.0f, 0.0f, static_cast<float>(kExtent.width), static_cast<float>(kExtent.height)};
    draw.external = &source;
    consumer.renderer->begin(*shot.list, *shot.target, desc);
    sink.draw_texture(draw);
    sink.draw_texture(draw);
    consumer.renderer->end();
    shot.list->copy_target_to_buffer(*shot.target, *shot.readback);
    expect(source.sync == 3, "both quads ran the fence pair");
    shot.list->submit_async();
    if (expect(shot.list->wait(kTimeoutMs), "a list with the picture twice finishes")) {
        expect(worst_nv12(shot.pixels(), frame, {}) <= 2, "the sink draws the picture");
    }
}

// A phone's portrait clip: the quad turns the picture, the texture stays as it was decoded.
void test_turns(Consumer& consumer) {
    auto producer = D3d11Producer::create(consumer.caps.adapter_luid,
                                          rhi::ExternalTextureFormat::Bgra8Unorm, kExtent);
    if (!expect(producer != nullptr, "turn producer")) {
        return;
    }
    std::vector<std::uint8_t> texels;
    for (std::uint32_t y = 0; y < kExtent.height; ++y) {
        for (std::uint32_t x = 0; x < kExtent.width; ++x) {
            texels.insert(texels.end(), {0, static_cast<std::uint8_t>(y * 5),
                                         static_cast<std::uint8_t>(x * 4), 255});
        }
    }
    producer->write_bgra(texels);
    producer->signal(1);
    auto imported = consumer.device->import_external_texture(producer->desc());
    if (!expect(imported.has_value(), "turn import")) {
        return;
    }
    std::uint64_t sync = 1;
    for (const gpu::QuarterTurn turn : {gpu::QuarterTurn::None, gpu::QuarterTurn::Cw90,
                                        gpu::QuarterTurn::Cw180, gpu::QuarterTurn::Cw270}) {
        const bool swapped = gpu::swaps_axes(turn);
        const rhi::Extent2D extent{swapped ? kExtent.height : kExtent.width,
                                   swapped ? kExtent.width : kExtent.height};
        Shot shot = record(consumer, **imported, extent, kWhole, turn);
        (*imported)->acquire(sync);
        sync = (*imported)->release();
        shot.list->submit();
        const std::vector<std::uint8_t> image = shot.pixels();
        int worst = 0;
        for (std::uint32_t y = 0; y < kExtent.height; ++y) {
            for (std::uint32_t x = 0; x < kExtent.width; ++x) {
                // Where a clockwise turn takes the texel (x, y).
                std::uint32_t to_x = x;
                std::uint32_t to_y = y;
                if (turn == gpu::QuarterTurn::Cw90) {
                    to_x = kExtent.height - 1 - y;
                    to_y = x;
                } else if (turn == gpu::QuarterTurn::Cw180) {
                    to_x = kExtent.width - 1 - x;
                    to_y = kExtent.height - 1 - y;
                } else if (turn == gpu::QuarterTurn::Cw270) {
                    to_x = y;
                    to_y = kExtent.width - 1 - x;
                }
                if (to_x < 2 && to_y < 2) {
                    continue; // record() draws a corner over it
                }
                const std::size_t at = (static_cast<std::size_t>(to_y) * extent.width + to_x) * 4;
                worst = std::max({worst, std::abs(image[at] - static_cast<int>(x * 4)),
                                  std::abs(image[at + 1] - static_cast<int>(y * 5))});
            }
        }
        expect(worst <= 1, "turn " + std::to_string(static_cast<int>(turn)) + " is off by " +
                               std::to_string(worst));
    }
}

// A decoder's coded height is larger than the picture: the padding must not bleed into it.
void test_crop(Consumer& consumer) {
    constexpr rhi::Extent2D kCoded{64, 64};
    auto producer =
        D3d11Producer::create(consumer.caps.adapter_luid, rhi::ExternalTextureFormat::Nv12, kCoded);
    if (!expect(producer != nullptr, "crop producer")) {
        return;
    }
    Nv12Frame frame{64, 64, std::vector<std::uint8_t>(64 * 64, 128),
                    std::vector<std::uint8_t>(64 * 32, 128)};
    std::fill(frame.luma.begin() + 64 * 48, frame.luma.end(), std::uint8_t{235});
    std::fill(frame.chroma.begin() + 64 * 24, frame.chroma.end(), std::uint8_t{250});
    producer->write(frame);
    producer->signal(1);
    auto imported = consumer.device->import_external_texture(producer->desc());
    if (!expect(imported.has_value(), "crop import")) {
        return;
    }
    Shot shot = record(consumer, **imported, {256, 192}, {0.0f, 0.0f, 1.0f, 0.75f});
    (*imported)->acquire(1);
    shot.list->submit();
    const std::vector<std::uint8_t> image = shot.pixels();
    const Rgb grey = reference_rgb(128, 128, 128, {});
    bool clean = true;
    for (std::size_t at = 256 * 4 * 4; at < image.size(); at += 4) {
        clean = clean && near_rgb({image[at], image[at + 1], image[at + 2]}, grey, 1);
    }
    expect(clean, "the coded padding bleeds into the picture");
}

// True when the backend ran.
bool run(const char* name, std::unique_ptr<rhi::Device> (*create)(const rhi::DeviceDesc&),
         rhi::Backend backend, int device_index) {
    backend_name = name;
    rhi::DeviceDesc desc;
    desc.backend = backend;
    desc.device_index = device_index;
    desc.validation = true;
    std::unique_ptr<rhi::Device> device;
    try {
        device = create(desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "external_interop: " << name << " not run (" << error.what()
                                << ")\n";
        return false;
    }
    Consumer consumer(std::move(device));
    if (!consumer.usable()) {
        tessera::testing::out() << "external_interop: " << name
                                << " not run (no NV12 interop on this adapter)\n";
        return false;
    }
    test_bgra(consumer);
    test_nv12(consumer);
    test_fence(consumer);
    test_sink_twice(consumer);
    test_turns(consumer);
    test_crop(consumer);
    consumer.device->wait_idle();
    expect(consumer.device->status() == rhi::DeviceStatus::Ready, "the device survived");
    return true;
}

} // namespace

// An optional argument is the device index, to check a second adapter by hand.
int main(int argc, char** argv) {
    const int device_index = argc > 1 ? std::stoi(argv[1]) : -1;
    bool ran = false;
    try {
        ran = run("vulkan", &vulkan::create_vulkan_device, rhi::Backend::Vulkan, device_index);
        expect(!vulkan::validation_active() || vulkan::validation_message_count() == 0,
               "the validation layer reported messages");
#if defined(TESSERA_TEST_HAS_D3D12)
        ran = run("d3d12", &d3d12::create_d3d12_device, rhi::Backend::D3D12, device_index) || ran;
#endif
    } catch (const std::exception& error) {
        expect(false, std::string("unexpected exception: ") + error.what());
    }
    if (failures == 0) {
        tessera::testing::out() << (ran ? "external_interop: ok\n" : "external_interop: skipped\n");
    }
    return failures == 0 ? 0 : 1;
}
