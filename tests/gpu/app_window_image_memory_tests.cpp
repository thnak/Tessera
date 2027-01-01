// SPDX-License-Identifier: MIT
//
// V-19: a window that has shown many images holds its texture cache budget, not twice that. The
// cache parks an evicted texture until the GPU is done with it, and the window driver has to
// release the parked ones as frames finish; it did not, so a gallery kept a second budget of
// evicted textures alive for good. One Image node walks through far more distinct assets than the
// cache holds, on a real window, and the device's texture bytes must stay at one cache's worth.
// Skips when the platform has no window backend or presentation surface.

#include "tessera/app/window.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <thread>
#include <vector>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif
#ifndef TESSERA_CHECKER_PNG
#error "TESSERA_CHECKER_PNG must point at tests/fixtures/assets/checker.png"
#endif

namespace {

using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;
using tessera::ui::assets::AssetBundle;
using tessera::ui::assets::AssetEntry;
using tessera::ui::style::compile_stylesheet;

// More than twice the window's 64-texture budget, so a parking lot that is never emptied fills.
constexpr std::size_t kImages = 200;
constexpr std::uint64_t kCacheEntries = 64;
// checker.png is 8x8 RGBA and is drawn scaled up, so each entry is one level.
constexpr std::uint64_t kEntryBytes = 8U * 8U * 4U;

void show(Node& node, const std::string& asset) {
    PaintData data;
    data.kind = PaintKind::Image;
    data.image_mut().asset = asset;
    node.set_paint_data(std::move(data));
}

// Pumps until two more frames are presented: the placeholder while the decode runs, then the image.
bool settle(tessera::app::WindowHost& host) {
    const std::uint32_t wanted = host.stats().presented + 2;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (host.stats().presented < wanted) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        if (!host.pump_once()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    return true;
}

std::uint64_t texture_bytes(const tessera::app::WindowHost& host) {
    namespace rhi = tessera::rendering::rhi;
    return host.device()
        ->memory_statistics()
        .categories[static_cast<std::size_t>(rhi::MemoryCategory::Texture)]
        .live_bytes;
}

} // namespace

int main() {
    std::ifstream in(TESSERA_CHECKER_PNG, std::ios::binary);
    const std::vector<char> png{std::istreambuf_iterator<char>(in),
                                std::istreambuf_iterator<char>()};
    if (png.empty()) {
        tessera::testing::err() << "app_window_image_memory: FAIL (fixture missing)\n";
        return 1;
    }
    // Bytes after IEND are ignored by the decoder, so each copy is a distinct image to the caches.
    std::vector<std::byte> data;
    std::vector<std::string> names;
    std::vector<std::size_t> offsets;
    names.reserve(kImages);
    for (std::size_t i = 0; i < kImages; ++i) {
        names.push_back("p" + std::to_string(1000 + i) + ".png");
        offsets.push_back(data.size());
        for (const char c : png) {
            data.push_back(static_cast<std::byte>(c));
        }
        data.push_back(static_cast<std::byte>(i));
    }
    std::vector<AssetEntry> entries;
    for (std::size_t i = 0; i < kImages; ++i) {
        entries.push_back(AssetEntry{names[i], static_cast<std::uint32_t>(offsets[i]),
                                     static_cast<std::uint32_t>(png.size() + 1), "image/png"});
    }
    const AssetBundle bundle(entries, std::span<const std::byte>(data));

    Node root(1);
    Node& image = root.add_child(std::make_unique<Node>(2));
    image.set_element_kind("Image");
    show(image, names[0]);

    tessera::app::WindowOptions options;
    options.title = "Tessera app-window image memory";
    options.width = 240;
    options.height = 240;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    options.image_assets = &bundle;
    // Synchronization validation: releasing a texture the GPU still reads would be reported.
    options.validation = true;
    tessera::app::WindowHost host(
        root, compile_stylesheet("Image { width: 160px; height: 160px; margin: 20px; }"), options);
    if (!host.available()) {
        tessera::testing::out() << "app_window_image_memory: skipped (no window backend or "
                                   "presentation surface)\n";
        return 0;
    }
    if (!settle(host)) {
        tessera::testing::err() << "app_window_image_memory: FAIL (nothing presented)\n";
        return 1;
    }
    const std::uint64_t one = texture_bytes(host);
    std::uint64_t peak = one;
    for (std::size_t i = 1; i < kImages; ++i) {
        show(image, names[i]);
        if (!settle(host)) {
            tessera::testing::err()
                << "app_window_image_memory: FAIL (image " << i << " did not present)\n";
            return 1;
        }
        peak = std::max(peak, texture_bytes(host));
    }
    // The first image is in `one`: the other 63 cache entries plus one parked texture may join it.
    const std::uint64_t allowed = one + kCacheEntries * kEntryBytes;
    tessera::testing::out() << "app_window_image_memory: texture bytes first " << one << ", peak "
                            << peak << ", allowed " << allowed << "\n";
    if (peak <= one) {
        tessera::testing::err() << "app_window_image_memory: FAIL (no image was uploaded)\n";
        return 1;
    }
    if (peak > allowed) {
        tessera::testing::err() << "app_window_image_memory: FAIL (evicted textures are kept)\n";
        return 1;
    }
    if (tessera::rendering::vulkan::validation_message_count() != 0) {
        tessera::testing::err() << "app_window_image_memory: FAIL (validation messages)\n";
        return 1;
    }
    return 0;
}
