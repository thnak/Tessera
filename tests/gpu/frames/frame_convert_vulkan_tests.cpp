// SPDX-License-Identifier: MIT
//
// The GPU conversion stage (issue #1836) on Vulkan (lavapipe): every format, colour filter
// pattern, depth and packing against the CPU reference of frame_convert_reference.hpp, with bands,
// levels and the display table, through the uploader and as a frame-graph pass, and a 100 MP
// Bayer16 frame whose counters show no CPU pixel pass. Skips without a Vulkan device.

#include "frame_convert_reference.hpp"
#include "frame_convert_support.hpp"
#include "tessera/frames/streaming_uploader.hpp"
#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph_executor.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"

#include <array>
#include <exception>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace tessera::tests::frame_convert;
namespace fg = tessera::rendering::frame_graph;

constexpr std::array kPatterns{frames::CfaPattern::Rggb, frames::CfaPattern::Bggr,
                               frames::CfaPattern::Grbg, frames::CfaPattern::Gbrg};

// Grey and Bayer must match exactly: the kernel computes them in integers.
void sensor_formats(Harness& harness) {
    using frames::SamplePacking;
    struct Form {
        std::uint8_t depth;
        SamplePacking packing;
        bool wide;
    };
    constexpr std::array<Form, 8> kForms{{{8, SamplePacking::LsbAligned, false},
                                          {10, SamplePacking::LsbAligned, true},
                                          {12, SamplePacking::LsbAligned, true},
                                          {16, SamplePacking::LsbAligned, true},
                                          {10, SamplePacking::MsbAligned, true},
                                          {12, SamplePacking::MsbAligned, true},
                                          {10, SamplePacking::Packed, true},
                                          {12, SamplePacking::Packed, true}}};
    for (const Form& form : kForms) {
        const std::string label = std::to_string(form.depth) + " bit, packing " +
                                  std::to_string(static_cast<int>(form.packing));
        frames::ImageDesc desc{22, 14, 0, form.wide ? frames::PixelFormat::Gray16
                                                    : frames::PixelFormat::Gray8};
        desc.sensor.bit_depth = form.depth;
        desc.sensor.packing = form.packing;
        harness.check("mono " + label, desc, {}, 0);
        desc.format = form.wide ? frames::PixelFormat::Bayer16 : frames::PixelFormat::Bayer8;
        for (const frames::CfaPattern pattern : kPatterns) {
            desc.sensor.cfa = pattern;
            harness.check("bayer " + label + ", cfa " +
                              std::to_string(static_cast<int>(pattern)),
                          desc, {}, 0);
        }
    }
}

void levels_and_table(Harness& harness) {
    frames::ImageDesc desc{37, 11, 90, frames::PixelFormat::Gray16}; // odd width, padded rows
    desc.sensor.bit_depth = 12;
    desc.sensor.black_level = 200;
    desc.sensor.white_level = 3900;
    harness.check("source levels", desc, {}, 0);
    frames::DisplaySettings settings;
    settings.window = frames::LevelWindow{1000, 1400};
    harness.check("window", desc, settings, 0);
    auto lut = std::make_shared<frames::DisplayLut>();
    for (std::uint32_t i = 0; i < lut->size(); ++i) {
        (*lut)[i] = (i >> 4U) | ((255U - (i >> 4U)) << 8U) | (((i >> 2U) & 0xffU) << 16U);
    }
    settings.lut = lut;
    harness.check("window and table", desc, settings, 0);
    desc.format = frames::PixelFormat::Bayer16;
    desc.stride = 80;
    harness.check("bayer window and table", desc, settings, 0);
}

void colour_formats(Harness& harness) {
    for (const auto format : {frames::PixelFormat::Rgb8, frames::PixelFormat::Bgr8,
                              frames::PixelFormat::Rgba8, frames::PixelFormat::Bgra8}) {
        frames::ImageDesc desc{21, 9, 0, format};
        harness.check("rgb " + std::to_string(static_cast<int>(format)), desc, {}, 0);
        desc.stride = desc.row_bytes() + 7;
        harness.check("padded rgb " + std::to_string(static_cast<int>(format)), desc, {}, 0);
    }
    for (const auto format : {frames::PixelFormat::Nv12, frames::PixelFormat::Yuy2}) {
        for (const auto matrix : {rhi::YuvMatrix::Bt601, rhi::YuvMatrix::Bt709,
                                  rhi::YuvMatrix::Bt2020}) {
            for (const auto range : {rhi::YuvRange::Limited, rhi::YuvRange::Full}) {
                frames::ImageDesc desc{26, 16, 32, format};
                desc.stride = format == frames::PixelFormat::Yuy2 ? 60 : 32;
                desc.color.matrix = matrix;
                desc.color.range = range;
                harness.check("yuv " + std::to_string(static_cast<int>(format)) + " matrix " +
                                  std::to_string(static_cast<int>(matrix)) + " range " +
                                  std::to_string(static_cast<int>(range)),
                              desc, {}, 1);
            }
        }
        for (const auto siting : {rhi::ChromaSiting::Center, rhi::ChromaSiting::TopLeft}) {
            frames::ImageDesc desc{24, 12, 0, format};
            desc.color.siting = siting;
            harness.check("siting " + std::to_string(static_cast<int>(siting)), desc, {}, 1);
        }
    }
}

// A band limit of a few rows: the halo rows and the reuse of the output buffer have to hold.
void banded(Harness& harness) {
    for (const auto format : {frames::PixelFormat::Bayer16, frames::PixelFormat::Nv12,
                              frames::PixelFormat::Yuy2, frames::PixelFormat::Rgb8}) {
        frames::ImageDesc desc{32, 30, 0, format};
        constexpr std::size_t kBand = 256 * 8; // five output rows
        frames::FrameConverter converter(harness.device, kBand);
        expect(converter.prepare(desc) == frames::ConvertSupport::Supported, "banded prepare");
        const std::uint64_t before = converter.stats().dispatches;
        const int tolerance = format == frames::PixelFormat::Nv12 ||
                                      format == frames::PixelFormat::Yuy2
                                  ? 1
                                  : 0;
        harness.check("banded " + std::to_string(static_cast<int>(format)), converter, desc, {},
                      tolerance);
        expect(converter.stats().dispatches - before == 6, "six bands of five rows");
    }
}

void through_uploader_and_graph(Harness& harness) {
    frames::ImageDesc desc{40, 24, 0, frames::PixelFormat::Bayer16};
    desc.sensor.bit_depth = 12;
    const std::vector<std::uint8_t> bytes = synthetic(desc);
    frames::ImagePool pool(1, 0);
    const frames::ImageHandle frame = pool.borrow(desc, {}, bytes.data(), nullptr, nullptr);
    const Pixels expected = reference(desc, bytes, {});

    frames::StreamingUploader uploader(harness.device);
    auto texture = harness.texture(desc.width, desc.height);
    expect(uploader.begin(frame, *texture) == frames::UploadStatus::Started, "uploader starts");
    expect(uploader.submit() == 1, "uploader submits");
    harness.device.wait_idle();
    uploader.poll(0.0);
    expect(uploader.idle(), "uploader idles");
    harness.compare("uploader", harness.read(*texture, 0, 0, desc.width, desc.height), expected,
                    0);

    frames::FrameConverter converter(harness.device);
    expect(converter.prepare(desc) == frames::ConvertSupport::Supported && converter.write(frame),
           "graph prepare");
    auto target = harness.texture(desc.width, desc.height);
    fg::FrameGraph graph({4, 4, 8, 4, 16, 16});
    fg::ResourceDesc resource;
    resource.kind = fg::ResourceKind::Texture;
    resource.lifetime = fg::ResourceLifetime::Imported;
    resource.extent = {desc.width, desc.height};
    resource.initial_state = fg::ResourceState::ShaderRead;
    resource.final_state = fg::ResourceState::ShaderRead;
    resource.side_effect = true;
    const auto id = graph.add_resource(resource);
    expect(id.has_value() && converter.add_pass(graph, *id, *target).has_value(), "graph pass");
    fg::CompiledFrameGraph plan({4, 4, 8, 4, 16, 16});
    const bool compiled = plan.compile(graph, fg::CompileDesc{}).has_value();
    expect(compiled, "graph compiles");
    if (!compiled) {
        return;
    }
    std::array<fg::FrameGraphResourceBinding, 1> bindings{};
    bindings[0].texture = target.get();
    std::array<rhi::ResourceStateTransition, 16> scratch{};
    auto commands = harness.device.create_command_list();
    expect(fg::record_frame_graph(plan, *commands, bindings, scratch), "graph records");
    commands->submit();
    harness.device.wait_idle();
    harness.compare("graph", harness.read(*target, 0, 0, desc.width, desc.height), expected, 0);
}

// 100 MP of Bayer16: the CPU copies the 201 MB of samples once, and nothing else.
void hundred_megapixels(Harness& harness) {
    frames::ImageDesc desc{12288, 8192, 0, frames::PixelFormat::Bayer16};
    desc.sensor.bit_depth = 12;
    const std::vector<std::uint8_t> bytes = synthetic(desc);
    frames::ImagePool pool(1, 0);
    const frames::ImageHandle frame = pool.borrow(desc, {}, bytes.data(), nullptr, nullptr);
    frames::FrameConverter converter(harness.device);
    expect(converter.prepare(desc) == frames::ConvertSupport::Supported, "100 MP is supported");
    expect(converter.write(frame), "100 MP write");
    auto texture = harness.texture(desc.width, desc.height);
    auto commands = harness.device.create_command_list();
    converter.record(*commands, *texture);
    commands->submit();
    harness.device.wait_idle();
    const frames::ConvertStats stats = converter.stats();
    expect(stats.cpu_bytes_copied >= bytes.size() &&
               stats.cpu_bytes_copied < bytes.size() + bytes.size() / 100,
           "the CPU copied the source bytes once (plus the band halo rows)");
    expect(stats.frames == 1 && stats.dispatches == 4, "four bands, one dispatch each");
    // Corners, a band seam and the middle, against the reference of those pixels.
    constexpr std::uint32_t kPatch = 16;
    const std::uint32_t seam = static_cast<std::uint32_t>(frames::kMaxStorageBinding / 49152) - 3U;
    const std::array<std::array<std::uint32_t, 2>, 5> kAt{{{0, 0},
                                                           {desc.width - kPatch, 0},
                                                           {6000, seam - kPatch / 2},
                                                           {0, desc.height - kPatch},
                                                           {desc.width - kPatch,
                                                            desc.height - kPatch}}};
    for (const auto& at : kAt) {
        harness.compare("100 MP at " + std::to_string(at[0]) + "," + std::to_string(at[1]),
                        harness.read(*texture, at[0], at[1], kPatch, kPatch),
                        reference_region(desc, bytes, {}, at[0], at[1], kPatch, kPatch), 0);
    }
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
        tessera::testing::out() << "frame_convert_vulkan: skipped (" << error.what() << ")\n";
        return 0;
    }
    try {
        Harness harness(*device);
        sensor_formats(harness);
        levels_and_table(harness);
        colour_formats(harness);
        banded(harness);
        through_uploader_and_graph(harness);
        hundred_megapixels(harness);
    } catch (const std::exception& error) {
        tessera::testing::err() << "frame_convert_vulkan: unexpected: " << error.what() << "\n";
        return 2;
    }
    return failures == 0 ? 0 : 1;
}
