// SPDX-License-Identifier: MIT
//
// The conversion stage without a GPU (issue #1836): frame layouts, the capability query, the bands
// of a 100 MP image and the recorded work on the null compute device. The pixels are checked by
// frame_convert_vulkan.

#include "tessera/frames/streaming_uploader.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace frames = tessera::frames;
namespace rhi = tessera::rendering::rhi;
namespace null = tessera::rendering::null;
using frames::ConvertSupport;
using frames::PixelFormat;

// The kernel is built only where CMake found glslc (src/frames/CMakeLists.txt).
#ifdef TESSERA_FRAMES_HAS_KERNEL
constexpr bool kHasKernel = true;
#else
constexpr bool kHasKernel = false;
#endif

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "frames_convert: " << message << "\n";
        ++failures;
    }
}

void layouts() {
    expect(frames::ImageDesc{8, 4, 0, PixelFormat::Nv12}.byte_size() == 48, "nv12 planes");
    expect(frames::ImageDesc{8, 4, 16, PixelFormat::Nv12}.byte_size() == 88, "padded nv12");
    frames::ImageDesc packed{5, 2, 0, PixelFormat::Bayer16};
    packed.sensor = {.bit_depth = 12, .packing = frames::SamplePacking::Packed};
    expect(packed.valid() && packed.row_bytes() == 8 && packed.byte_size() == 16, "packed rows");
    expect(!frames::ImageDesc{7, 4, 0, PixelFormat::Nv12}.valid(), "odd nv12");
    expect(!frames::ImageDesc{7, 4, 0, PixelFormat::Yuy2}.valid(), "odd yuy2");
    packed.sensor.bit_depth = 14;
    expect(!packed.valid(), "no packed 14-bit");
    frames::ImageDesc deep{4, 4, 0, PixelFormat::Gray8};
    deep.sensor.bit_depth = 10;
    expect(!deep.valid(), "10 bits do not fit a byte");
    frames::ImagePool pool(1, 1024);
    expect(!pool.acquire({7, 4, 0, PixelFormat::Nv12}, {}), "the pool refuses a bad layout");
}

void capability_query() {
    auto plain = null::create_null_device({});
    auto device = null::create_null_compute_device({});
    const frames::ImageDesc bayer{64, 32, 0, PixelFormat::Bayer16};
    const auto ask = [&](const frames::ImageDesc& desc,
                         const frames::DisplaySettings& settings = {}) {
        return frames::conversion_support(*device, desc, settings);
    };
    expect(frames::conversion_support(*plain, bayer) == ConvertSupport::NoCompute, "no compute");
    if (!kHasKernel) {
        expect(ask(bayer) == ConvertSupport::NoKernel, "a build without glslc has no kernel");
        return;
    }
    expect(ask(bayer) == ConvertSupport::Supported, "supported");
    expect(ask({1, 32, 0, PixelFormat::Bayer8}) == ConvertSupport::BadImage, "one column");
    frames::ImageDesc levels = bayer;
    levels.sensor = {.bit_depth = 10, .black_level = 500, .white_level = 400};
    expect(ask(levels) == ConvertSupport::BadImage, "black above white");
    frames::DisplaySettings window;
    window.window = frames::LevelWindow{10, 10};
    expect(ask(bayer, window) == ConvertSupport::UnsupportedSettings, "empty window");
    window.window = frames::LevelWindow{0, 10};
    expect(ask({64, 32, 0, PixelFormat::Nv12}, window) == ConvertSupport::UnsupportedSettings,
           "no window on colour");
    frames::ImageDesc hdr{64, 32, 0, PixelFormat::Nv12};
    hdr.color.transfer = rhi::YuvTransfer::Pq;
    expect(ask(hdr) == ConvertSupport::UnsupportedColor, "HDR");
    expect(frames::conversion_support(*device, bayer, {}, 512) == ConvertSupport::TooLarge,
           "a band limit below a few rows");
}

void banded_work_is_recorded() {
    auto device = null::create_null_compute_device({});
    // 64 pixels make 256-byte output rows: a 2 KiB limit is eight rows, five of them per band.
    frames::FrameConverter converter(*device, 2048);
    const frames::ImageDesc desc{64, 20, 0, PixelFormat::Bayer16};
    expect(converter.prepare(desc) == ConvertSupport::Supported, "prepared");
    expect(converter.device_bytes() == converter.planned_bytes(desc), "the budget is exact");
    const std::size_t held = converter.device_bytes();
    std::vector<std::uint8_t> bytes(desc.byte_size(), 7);
    frames::ImagePool pool(1, 0);
    expect(converter.write(pool.borrow(desc, {}, bytes.data(), nullptr, nullptr)), "written");
    expect(!converter.write(
               pool.borrow({64, 18, 0, PixelFormat::Bayer16}, {}, bytes.data(), nullptr, nullptr)),
           "another shape needs prepare");
    // Three inner band edges each read one row on both sides.
    expect(converter.stats().cpu_bytes_copied == (20 + 6) * 128, "source bytes and halo rows");
    auto texture = device->create_texture({{64, 20}});
    auto commands = device->create_command_list();
    converter.record(*commands, *texture);
    commands->submit();
    const auto& stats = static_cast<const null::NullCommandList&>(*commands).stats();
    expect(stats.dispatches.size() == 4 && stats.dispatches[0].x == 8 && stats.dispatches[0].y == 1,
           "one dispatch per band");
    expect(converter.stats().frames == 1 && converter.stats().dispatches == 4, "counted");
    expect(converter.prepare(desc) == ConvertSupport::Supported && converter.device_bytes() == held,
           "the same shape allocates nothing");
}

void uploader_converts() {
    auto device = null::create_null_compute_device({});
    frames::ImagePool pool(2, 4096);
    const frames::ImageDesc desc{16, 4, 0, PixelFormat::Gray16};
    auto writer = pool.acquire(desc, {});
    const frames::ImageHandle frame = std::move(*writer).publish();
    frames::UploadConfig config;
    config.max_staging_bytes = 64;
    frames::StreamingUploader small(*device, config);
    auto rgba = device->create_texture({{16, 4}});
    expect(small.begin(frame, *rgba) == frames::UploadStatus::OverBudget, "conversion budget");

    frames::StreamingUploader uploader(*device);
    expect(uploader.begin(frame, *rgba) == frames::UploadStatus::Started, "16-bit grey starts");
    expect(uploader.submit() == 1 && uploader.stats().bytes == 128, "source bytes counted");
    uploader.poll(0.0);
    const std::size_t held = uploader.stats().staging_bytes;
    expect(uploader.idle() && held > 0, "idle, buffers charged");

    config = {};
    config.display.window = frames::LevelWindow{0, 100};
    const frames::ImageDesc grey8{16, 4, 0, PixelFormat::Gray8};
    expect(frames::destination_format(*device, grey8, config) == rhi::TextureFormat::R8G8B8A8Unorm,
           "a window sends 8-bit grey through the conversion");
    expect(frames::destination_format(*device, grey8, {}) == rhi::TextureFormat::R8Unorm,
           "plain 8-bit grey uploads as it is");
    expect(frames::destination_format(*device, {16, 4, 0, PixelFormat::Rgba8}, config) ==
               rhi::TextureFormat::R8G8B8A8Unorm,
           "a window does not touch colour");
}

} // namespace

int main() {
    layouts();
    capability_query();
    if (kHasKernel) {
        banded_work_is_recorded();
        uploader_converts();
    }
    return failures == 0 ? 0 : 1;
}
