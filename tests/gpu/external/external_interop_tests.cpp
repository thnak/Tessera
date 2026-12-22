// SPDX-License-Identifier: MIT
//
// External texture import on real Windows devices (issue #1302): a D3D11 producer's BGRA, NV12 and
// P010 textures drawn by Batched2DRenderer on Vulkan and D3D12, read back against a CPU conversion,
// and the shared-fence handshake in both directions. Offscreen only. It asserts pixels within a
// tolerance and never writes a golden, because this is a real GPU.

#include "d3d11_producer.hpp"
#include "interop_consumer.hpp"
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

// How far the picture of a new producer is from the CPU conversion; 255 when there is none.
int draw_yuv(Consumer& consumer, rhi::ExternalTextureFormat format, bool split,
             rhi::Extent2D extent, rhi::YuvColorInfo info, std::uint32_t step) {
    auto producer = D3d11Producer::create(consumer.caps.adapter_luid, format, extent, split);
    if (!expect(producer != nullptr, "YUV producer")) {
        return 255;
    }
    const Nv12Frame frame = nv12_pattern(extent.width, extent.height, 1);
    producer->write(frame);
    producer->signal(1);
    auto imported = consumer.device->import_external_texture(producer->desc(info));
    if (!expect(imported.has_value(), "YUV import")) {
        return 255;
    }
    Shot shot = record(consumer, **imported, extent);
    (*imported)->acquire(1);
    shot.list->submit();
    const std::vector<std::uint8_t> image = shot.pixels();
    expect(pixel(image, 0, 0) == Rgb{0, 255, 0}, "the quad after the picture is intact");
    return worst_nv12(image, frame, info, step);
}

// Every format in every form the device takes; the other ones are refused.
void test_yuv(Consumer& consumer) {
    for (const auto format : {rhi::ExternalTextureFormat::Nv12, rhi::ExternalTextureFormat::P010}) {
        const bool deep = format == rhi::ExternalTextureFormat::P010;
        for (const bool split : {false, true}) {
            const std::string form =
                std::string(deep ? "P010" : "NV12") + (split ? " split " : " ");
            if (!consumer.caps.imports(format, split)) {
                rhi::ExternalTextureDesc desc;
                desc.handle_type = rhi::ExternalHandleType::D3D11Texture;
                desc.handle = 4;
                desc.chroma_handle = split ? 8 : 0;
                desc.extent = kExtent;
                desc.format = format;
                const auto refused = consumer.device->import_external_texture(desc);
                expect(!refused && refused.error() == rhi::ExternalTextureError::Unsupported,
                       form + "is refused");
                tessera::testing::out()
                    << "external_interop: " << backend_name << " " << form << "not importable\n";
                continue;
            }
            int worst = 0;
            for (const rhi::YuvColorInfo info : kColorInfos) {
                if (deep && info.range == rhi::YuvRange::Full) {
                    continue; // the producer's codes are the limited range's
                }
                const int error = draw_yuv(consumer, format, split, kExtent, info, 1);
                expect(error <= 2,
                       form + color_label(info) + " is off by " + std::to_string(error));
                worst = std::max(worst, error);
            }
            // The driver's layout depends on the size, so the ones of real video too.
            for (const rhi::Extent2D extent : {rhi::Extent2D{256, 256},
                                               rhi::Extent2D{640, 360},
                                               rhi::Extent2D{1920, 1080},
                                               {3840, 2160}}) {
                const int error = draw_yuv(consumer, format, split, extent, {}, 7);
                expect(error <= 2, form + std::to_string(extent.width) + " wide is off by " +
                                       std::to_string(error));
                worst = std::max(worst, error);
            }
            tessera::testing::out()
                << "external_interop: " << backend_name << " " << form << "worst " << worst << "\n";
        }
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
    auto producer = consumer.nv12_producer(kExtent);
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
    auto producer = consumer.nv12_producer(kExtent);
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
    auto producer = consumer.nv12_producer(kCoded);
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
    test_yuv(consumer);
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
