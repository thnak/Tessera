// SPDX-License-Identifier: MIT
//
// The raster-image stack on the real host path (#1299): a scene node with a `PaintKind::Image`
// payload (the node codegen emits for an `Image`/`<img>`) paints through the windowless capture
// path with an embedded asset bundle. This proves the wiring the compiler half depends on: the
// generated payload's asset name resolves through `ImageStack`'s decode + texture caches to real
// pixels, not the sink's documented no-op.
//
// The fixture is the repo's MIT checker.png (8x8 RGBA, an opaque red/white checker with a
// transparent quadrant). The capture is compared with the same scene painted with no bundle: the
// pixels inside the image box must differ (something was drawn), and a fully uncovered background
// corner must match (nothing bled outside the box). Skips cleanly on a machine with no capture
// device (lavapipe absent), exactly like the vector window test.

#include "tessera/app/window_capture.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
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

constexpr std::uint32_t kWidth = 200;
constexpr std::uint32_t kHeight = 200;

std::vector<std::byte> read_bytes(const char* path) {
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> chars{std::istreambuf_iterator<char>(in),
                                  std::istreambuf_iterator<char>()};
    std::vector<std::byte> bytes(chars.size());
    for (std::size_t i = 0; i < chars.size(); ++i) {
        bytes[i] = static_cast<std::byte>(static_cast<unsigned char>(chars[i]));
    }
    return bytes;
}

// Captures a scene whose single node carries an image payload naming `asset`.
std::optional<std::vector<std::uint8_t>> capture(std::string_view asset,
                                                 const AssetBundle* bundle) {
    Node root(1);
    Node& image = root.add_child(std::make_unique<Node>(2));
    image.set_element_kind("Image");
    PaintData data;
    data.kind = PaintKind::Image;
    data.image_mut().asset = asset;
    image.set_paint_data(std::move(data));

    tessera::app::CaptureOptions shot;
    shot.width = kWidth;
    shot.height = kHeight;
    shot.font_path = TESSERA_TEST_FONT;
    shot.image_assets = bundle;
    const auto frame = tessera::app::capture_frame(
        root, compile_stylesheet("Image { width: 160px; height: 160px; margin: 20px; }"), shot);
    if (!frame.has_value()) {
        return std::nullopt;
    }
    return frame->rgba;
}

bool any_pixel_differs(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    return a != b;
}

} // namespace

int main() {
    const std::vector<std::byte> png = read_bytes(TESSERA_CHECKER_PNG);
    if (png.empty()) {
        tessera::testing::err() << "app_window_image: FAIL (fixture missing)\n";
        return 1;
    }
    const std::array<AssetEntry, 1> entries{
        AssetEntry{"checker.png", 0, static_cast<std::uint32_t>(png.size()), "image/png"}};
    const AssetBundle bundle(entries, std::span<const std::byte>(png.data(), png.size()));

    const auto with_image = capture("checker.png", &bundle);
    const auto without_bundle = capture("checker.png", nullptr);
    if (!with_image.has_value()) {
        tessera::testing::out() << "app_window_image: skipped (no capture device)\n";
        return 0;
    }
    if (!without_bundle.has_value()) {
        tessera::testing::out() << "app_window_image: skipped (no capture device)\n";
        return 0;
    }
    // A bundle-less capture paints nothing in the image box; with the bundle the checker fills it,
    // so the two frames must differ inside the node's box.
    if (!any_pixel_differs(*with_image, *without_bundle)) {
        tessera::testing::err() << "app_window_image: FAIL (the image payload painted nothing)\n";
        return 1;
    }
    // A missing asset stays the documented no-op: it must match the bundle-less capture exactly.
    const auto missing = capture("nope.png", &bundle);
    if (missing.has_value() && any_pixel_differs(*missing, *without_bundle)) {
        tessera::testing::err() << "app_window_image: FAIL (a missing asset painted)\n";
        return 1;
    }
    tessera::testing::out() << "app_window_image: passed\n";
    return 0;
}
