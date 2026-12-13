// SPDX-License-Identifier: MIT
//
// Phase-0 measurement for ADR-083 (persistent frame target): on the real device, what a presented
// frame costs today (a full redraw), what a partial redraw into a persistent target would cost for
// typical damage sizes, and what the composite into the swapchain costs (a full-window copy, a
// damage-only copy, and the scaled blit of the adaptive render scale). Offscreen targets stand in
// for swapchain images; no window is opened. GPU time comes from the timestamp pair of each
// submission, CPU time is the recording wall time. Prints a table; not a pass/fail test.
//
//   frame_target_measure [--frames N] [--sizes 1920x1080,2560x1440,3840x2160] [--columns N]
//
// Run on the iGPU with VK_LOADER_DEVICE_ID_FILTER set to its device id.

#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/redraw_plan.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
using tessera::rendering::RedrawPlan;
using tessera::rendering::gpu::Batched2DConfig;
using tessera::rendering::gpu::Batched2DRenderer;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::style::ComputedStyle;

using Clock = std::chrono::steady_clock;

class StubStyles final : public tessera::ui::paint::StyleProvider {
public:
    void set(NodeId id, ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? ComputedStyle{} : found->second;
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
};

void clear_tree(Node& node) {
    node.clear_dirty(tessera::ui::Dirty::All);
    for (const auto& child : node.children()) {
        clear_tree(*child);
    }
}

// An app-like page that covers the whole target: a background, a grid of rounded, bordered cards
// and eight rounded children per card. The grid has `columns` columns at every size, so a larger
// target has larger cards and the same node count (about 9 * columns * rows + 1).
struct Scene {
    Node root{1};
    StubStyles styles;
    std::size_t nodes = 1;

    Scene(rhi::Extent2D extent, std::uint32_t columns) {
        const float width = static_cast<float>(extent.width);
        const float height = static_cast<float>(extent.height);
        root.set_bounds({0.0f, 0.0f, width, height});
        ComputedStyle page;
        page.set("background-color", "#101830");
        styles.set(1, page);
        const float gap = 16.0f;
        const float card_w =
            (width - gap * static_cast<float>(columns + 1)) / static_cast<float>(columns);
        const float card_h = card_w * 0.55f;
        const auto rows = static_cast<std::uint32_t>((height - gap) / (card_h + gap)) + 1;
        NodeId next = 2;
        for (std::uint32_t row = 0; row < rows; ++row) {
            for (std::uint32_t column = 0; column < columns; ++column) {
                auto card = std::make_unique<Node>(next);
                card->set_bounds({gap + static_cast<float>(column) * (card_w + gap),
                                  gap + static_cast<float>(row) * (card_h + gap), card_w, card_h});
                ComputedStyle style;
                style.set("background-color", "#2850a0");
                style.set("border-radius", "12px");
                style.set("border-width", "1px");
                style.set("border-color", "#6080c0");
                styles.set(next++, style);
                const float leaf_w = (card_w - 5.0f * 8.0f) / 4.0f;
                const float leaf_h = (card_h - 3.0f * 8.0f) / 2.0f;
                for (std::uint32_t child = 0; child < 8; ++child) {
                    auto leaf = std::make_unique<Node>(next);
                    leaf->set_bounds({8.0f + static_cast<float>(child % 4) * (leaf_w + 8.0f),
                                      8.0f + static_cast<float>(child / 4) * (leaf_h + 8.0f),
                                      leaf_w, leaf_h});
                    ComputedStyle leaf_style;
                    leaf_style.set("background-color", child % 2 == 0 ? "#f0c040" : "#40c0a0");
                    leaf_style.set("border-radius", "8px");
                    styles.set(next++, leaf_style);
                    card->add_child(std::move(leaf));
                }
                root.add_child(std::move(card));
            }
        }
        nodes = static_cast<std::size_t>(next - 1);
        clear_tree(root);
    }
};

struct Stat {
    double gpu_median = 0.0;
    double gpu_p95 = 0.0;
    double cpu_median = 0.0;
    bool gpu = false;
};

double percentile(std::vector<double> values, double p) {
    if (values.empty()) {
        return 0.0;
    }
    std::sort(values.begin(), values.end());
    const auto index = static_cast<std::size_t>(p * static_cast<double>(values.size() - 1) + 0.5);
    return values[std::min(index, values.size() - 1)];
}

// Records `body` into a fresh list per iteration, submits synchronously, and reads the GPU
// timestamp pair of that submission. The CPU number is the recording time up to the submit.
Stat measure(rhi::Device& device, int frames, const std::function<void(rhi::CommandList&)>& body) {
    std::vector<double> gpu;
    std::vector<double> cpu;
    for (int frame = 0; frame < frames + 3; ++frame) {
        auto commands = device.create_command_list();
        const bool stamped = commands->begin_gpu_timestamps(0);
        const auto start = Clock::now();
        body(*commands);
        const double recorded =
            std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        commands->submit();
        if (frame < 3) {
            continue; // the first frames create pipelines, arenas and glyph state
        }
        cpu.push_back(recorded);
        double ms = 0.0;
        if (stamped && commands->gpu_frame_time_ms(ms)) {
            gpu.push_back(ms);
        }
    }
    Stat stat;
    stat.gpu = !gpu.empty();
    stat.gpu_median = percentile(gpu, 0.5);
    stat.gpu_p95 = percentile(gpu, 0.95);
    stat.cpu_median = percentile(cpu, 0.5);
    return stat;
}

void row(const std::string& name, const Stat& s, double area_ratio) {
    // One printed line across several statements: a fresh err-stream statement starts from the
    // default formatting again, so the fixed/precision state the line relies on is restated in
    // each statement (what the shared std::cout carried implicitly).
    tessera::testing::out() << "  " << tessera::testing::left << tessera::testing::setw(34) << name
                            << tessera::testing::right;
    if (s.gpu) {
        tessera::testing::out() << tessera::testing::fixed << tessera::testing::setprecision(3)
                                << " gpu med " << tessera::testing::setw(7) << s.gpu_median
                                << " p95 " << tessera::testing::setw(7) << s.gpu_p95;
    } else {
        tessera::testing::out() << " gpu      n/a           ";
    }
    tessera::testing::out() << tessera::testing::fixed << tessera::testing::setprecision(3)
                            << "  cpu " << tessera::testing::setw(7) << s.cpu_median << " ms  area "
                            << tessera::testing::setprecision(4) << tessera::testing::setw(7)
                            << area_ratio * 100.0 << "%\n";
}

rhi::RenderTargetDesc desc_of(rhi::Extent2D extent, rhi::LoadOp load) {
    rhi::RenderTargetDesc desc;
    desc.extent = extent;
    desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    desc.load_op = load;
    desc.clear_color = rhi::rgba8(16, 24, 48);
    return desc;
}

struct Region {
    const char* name;
    rhi::Scissor rect;
};

std::vector<rhi::Extent2D> parse_sizes(const std::string& text) {
    std::vector<rhi::Extent2D> sizes;
    std::stringstream stream(text);
    std::string item;
    while (std::getline(stream, item, ',')) {
        const auto x = item.find('x');
        if (x != std::string::npos) {
            sizes.push_back({static_cast<std::uint32_t>(std::atoi(item.substr(0, x).c_str())),
                             static_cast<std::uint32_t>(std::atoi(item.substr(x + 1).c_str()))});
        }
    }
    return sizes;
}

} // namespace

int main(int argc, char** argv) {
    int frames = 120;
    std::uint32_t columns = 6;
    std::vector<rhi::Extent2D> sizes = {{1920, 1080}, {2560, 1440}, {3840, 2160}};
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string flag = argv[i];
        if (flag == "--frames") {
            frames = std::max(1, std::atoi(argv[i + 1]));
        } else if (flag == "--sizes") {
            sizes = parse_sizes(argv[i + 1]);
        } else if (flag == "--columns") {
            columns = static_cast<std::uint32_t>(std::max(1, std::atoi(argv[i + 1])));
        }
    }

    rhi::DeviceDesc device_desc;
    device_desc.backend = rhi::Backend::Vulkan;
    std::unique_ptr<rhi::Device> device;
    try {
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "vulkan: skipped (" << error.what() << ")\n";
        return 0;
    }
    const rhi::TextureFormat format = rhi::TextureFormat::R8G8B8A8Unorm;
    auto pipeline =
        device->create_pipeline(tessera::rendering::vulkan::batched2d_pipeline_desc(format));
    const std::array<std::uint8_t, 4> white_pixel = {255, 255, 255, 255};
    rhi::TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.pixels = white_pixel.data();
    white_desc.row_pitch = 4;
    auto white = device->create_texture(white_desc);
    tessera::testing::out() << "frame_target_measure: " << frames << " frames per row, RGBA8, "
                            << columns << " card columns\n";

    for (const rhi::Extent2D extent : sizes) {
        Scene scene(extent, columns);
        Batched2DConfig config;
        config.frames_in_flight = 1;
        Batched2DRenderer renderer(*device, *pipeline, *white, config);
        auto frame_target = device->create_render_target(desc_of(extent, rhi::LoadOp::Clear));
        auto image = device->create_render_target(desc_of(extent, rhi::LoadOp::Clear));
        const rhi::Extent2D scaled_extent{extent.width * 3 / 4, extent.height * 3 / 4};
        auto scaled = device->create_render_target(desc_of(scaled_extent, rhi::LoadOp::Clear));
        const double area = static_cast<double>(extent.width) * extent.height;
        const std::uint64_t bytes = static_cast<std::uint64_t>(area) * 4U;

        const auto paint = [&](rhi::CommandList& commands, rhi::RenderTarget& target,
                               const rhi::RenderTargetDesc& desc, const RedrawPlan* plan,
                               std::optional<rhi::Rect> cull) {
            if (plan != nullptr) {
                renderer.begin_damaged(commands, target, desc, *plan);
            } else {
                renderer.begin(commands, target, desc);
            }
            tessera::ui::paint::Batched2DSink sink(renderer);
            tessera::ui::paint::PaintContext context;
            context.cull = cull;
            (void)tessera::ui::paint::paint_scene(scene.root, scene.styles, sink, context);
            renderer.end();
        };

        tessera::testing::out() << "\n"
                                << extent.width << "x" << extent.height << " (" << scene.nodes
                                << " nodes, " << tessera::testing::setprecision(1)
                                << static_cast<double>(bytes) / 1.0e6 << " MB per full target)\n";
        const rhi::Rect whole{0.0f, 0.0f, static_cast<float>(extent.width),
                              static_cast<float>(extent.height)};
        row("full redraw (today's direct path)",
            measure(*device, frames,
                    [&](rhi::CommandList& c) {
                        paint(c, *frame_target, desc_of(extent, rhi::LoadOp::Clear), nullptr,
                              whole);
                    }),
            1.0);
        row("full redraw + full copy",
            measure(*device, frames,
                    [&](rhi::CommandList& c) {
                        paint(c, *frame_target, desc_of(extent, rhi::LoadOp::Clear), nullptr,
                              whole);
                        c.copy_target_region(*frame_target, {0, 0, extent.width, extent.height},
                                             *image);
                    }),
            1.0);
        row("full copy only (composite)",
            measure(*device, frames,
                    [&](rhi::CommandList& c) {
                        c.copy_target_region(*frame_target, {0, 0, extent.width, extent.height},
                                             *image);
                    }),
            1.0);
        // Seed the scaled target once so it has content for the blit rows.
        {
            auto c = device->create_command_list();
            renderer.begin(*c, *scaled, desc_of(scaled_extent, rhi::LoadOp::Clear));
            renderer.end();
            c->submit();
        }
        row("scaled blit 0.75 -> full (composite)",
            measure(
                *device, frames,
                [&](rhi::CommandList& c) { c.blit_target(*scaled, *image, rhi::Filter::Linear); }),
            1.0);

        const std::uint32_t w = extent.width;
        const std::uint32_t h = extent.height;
        const auto at = [](std::uint32_t x, std::uint32_t y, std::uint32_t width,
                           std::uint32_t height) {
            return rhi::Scissor{static_cast<std::int32_t>(x), static_cast<std::int32_t>(y), width,
                                height};
        };
        const std::vector<Region> regions = {
            {"caret 2x20", at(w / 3, h / 3, 2, 20)},
            {"hover 240x48", at(w / 4, h / 4, 240, 48)},
            {"typed line 640x28", at(w / 5, h / 2, 640, 28)},
            {"panel 10%", {0, 0, w / 4, h * 2 / 5}},
            {"half 50%", {0, 0, w / 2, h}},
        };
        for (const Region& region : regions) {
            RedrawPlan plan;
            plan.full_redraw = false;
            plan.scissors = {region.rect};
            const rhi::Rect cull{
                static_cast<float>(region.rect.x), static_cast<float>(region.rect.y),
                static_cast<float>(region.rect.width), static_cast<float>(region.rect.height)};
            const double ratio = static_cast<double>(region.rect.width) * region.rect.height / area;
            const std::string name = region.name;
            row("partial " + name,
                measure(*device, frames,
                        [&](rhi::CommandList& c) {
                            paint(c, *frame_target, desc_of(extent, rhi::LoadOp::Load), &plan,
                                  cull);
                        }),
                ratio);
            row("partial " + name + " + damage copy",
                measure(*device, frames,
                        [&](rhi::CommandList& c) {
                            paint(c, *frame_target, desc_of(extent, rhi::LoadOp::Load), &plan,
                                  cull);
                            c.copy_target_region(*frame_target, region.rect, *image,
                                                 {region.rect.x, region.rect.y});
                        }),
                ratio);
            row("partial " + name + " + full copy",
                measure(*device, frames,
                        [&](rhi::CommandList& c) {
                            paint(c, *frame_target, desc_of(extent, rhi::LoadOp::Load), &plan,
                                  cull);
                            c.copy_target_region(*frame_target, {0, 0, w, h}, *image);
                        }),
                ratio);
        }
    }
    return 0;
}
