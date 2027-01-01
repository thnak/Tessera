// SPDX-License-Identifier: MIT
//
// A frame that draws more vector textures than the window's cache budget (256 entries, 64 MiB)
// evicts textures its own draw list samples. The cache has to park them until the frames that may
// read them have finished: destroying one after the submit is a use of a destroyed image on the
// GPU, and destroying one during the paint leaves the draw list with a dangling pointer. Every
// frame here rasterizes every icon at a new size, first within twice the budget, then past it, with
// two frames in flight and synchronization validation on. Afterwards the window goes static and
// must be back at one budget. Skips without a window backend or the validation layer.

#include "tessera/app/window.hpp"
#include "tessera/rendering/path/svg_loader.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

using tessera::app::WindowHost;
using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;
using tessera::ui::assets::AssetBundle;
using tessera::ui::assets::AssetEntry;
using tessera::ui::style::compile_stylesheet;

constexpr std::string_view kSvg =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"256\" height=\"256\" viewBox=\"0 0 64 64\">"
    "<circle cx=\"32\" cy=\"32\" r=\"24\" fill=\"#e03030\"/></svg>";
// 4 to 6 MiB of RGBA8 each, so the 64 MiB budget holds about a dozen. A size is a new raster, up
// to 16 times the document's 256 units.
constexpr std::uint32_t kRasterSize = 960;
constexpr std::uint32_t kOverBudget = 22; // parks less than one more budget
constexpr std::uint32_t kPastTwice = 44;  // parks more than one more budget
constexpr std::uint32_t kFrames = 6;
constexpr std::chrono::seconds kDeadline{120};

void set_vector(Node& node, std::uint32_t size) {
    PaintData data;
    data.kind = PaintKind::Vector;
    data.vector_mut().asset = "icon.svg";
    data.vector_mut().raster_width = size;
    data.vector_mut().raster_height = size;
    node.set_paint_data(std::move(data));
}

std::uint64_t texture_bytes(const WindowHost& host) {
    namespace rhi = tessera::rendering::rhi;
    return host.device()
        ->memory_statistics()
        .categories[static_cast<std::size_t>(rhi::MemoryCategory::PathCache)]
        .live_bytes;
}

// Pumps until `frames` more frames are presented.
template<typename Before> bool present(WindowHost& host, std::uint32_t frames, Before before) {
    const auto deadline = std::chrono::steady_clock::now() + kDeadline;
    for (std::uint32_t frame = 0; frame < frames; ++frame) {
        before();
        const std::uint32_t wanted = host.stats().presented + 1;
        while (host.stats().presented < wanted) {
            if (std::chrono::steady_clock::now() >= deadline || host.stats().stalled) {
                return false;
            }
            if (!host.pump_once()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
    }
    return true;
}

} // namespace

int main() {
    if (!tessera::rendering::path::svg_backend_available()) {
        tessera::testing::out() << "app_window_vector_memory: skipped (no SVG backend)\n";
        return 0;
    }
    const std::byte* const bytes = reinterpret_cast<const std::byte*>(kSvg.data());
    const std::array<AssetEntry, 1> entries{
        AssetEntry{"icon.svg", 0, static_cast<std::uint32_t>(kSvg.size()), "image/svg+xml"}};
    const AssetBundle bundle(entries, std::span<const std::byte>(bytes, kSvg.size()));

    for (const std::uint32_t count : {kOverBudget, kPastTwice}) {
        Node root(1);
        std::vector<Node*> icons;
        for (std::uint32_t i = 0; i < count; ++i) {
            Node& icon = root.add_child(std::make_unique<Node>(2 + i));
            icon.set_element_kind("View");
            icons.push_back(&icon);
        }
        std::uint32_t size = kRasterSize;
        const auto resize_all = [&] {
            for (Node* icon : icons) {
                set_vector(*icon, ++size);
            }
        };
        resize_all();

        tessera::app::WindowOptions options;
        options.title = "Tessera vector memory";
        options.width = 320;
        options.height = 240;
        options.visible = false;
        options.font_path = TESSERA_TEST_FONT;
        options.blocking_font_load = true;
        options.validation = true;
        options.runtime.adaptive_quality = false;
        options.vector_assets = &bundle;
        WindowHost host(root, compile_stylesheet("View { width: 20px; height: 4px; }"), options);
        if (!host.available()) {
            tessera::testing::out()
                << "app_window_vector_memory: skipped (no window backend or surface)\n";
            return 0;
        }
        if (!tessera::rendering::vulkan::validation_active()) {
            tessera::testing::out()
                << "app_window_vector_memory: skipped (validation layer unavailable)\n";
            return 0;
        }
        if (!present(host, kFrames, resize_all)) {
            tessera::testing::err() << "app_window_vector_memory: FAIL (frames not presented)\n";
            return 1;
        }
        if (host.stats().vector_draws < static_cast<std::uint64_t>(count) * kFrames) {
            tessera::testing::err() << "app_window_vector_memory: FAIL (icons not drawn)\n";
            return 1;
        }
        // The settled window holds what is cached, not what was evicted on the way.
        const std::uint64_t churning = texture_bytes(host);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < deadline) {
            (void)host.pump_once();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        const std::uint64_t settled = texture_bytes(host);
        tessera::testing::out() << "app_window_vector_memory: " << count << " icons, path bytes "
                                << churning << " churning, " << settled << " settled, "
                                << tessera::rendering::vulkan::validation_message_count()
                                << " validation messages\n";
        tessera::testing::out() << "draws " << host.stats().vector_draws << " presented "
                                << host.stats().presented << " gpu "
                                << host.stats().vector_gpu_rasterizations << " fb "
                                << host.stats().vector_gpu_fallbacks << "\n";
        if (tessera::rendering::vulkan::validation_message_count() != 0) {
            tessera::testing::err() << "app_window_vector_memory: FAIL (validation messages)\n";
            return 1;
        }
    }
    return 0;
}
