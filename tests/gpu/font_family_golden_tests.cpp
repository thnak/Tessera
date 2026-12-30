// SPDX-License-Identifier: MIT
//
// Lavapipe golden of CSS `font-family` selection (V-01): two families at weight 700 on one screen,
// a list that falls back, a monospace run and a text field, each with its own face through
// AppHost + Batched2DSink, sized by the measurer of the same faces. Goldens come from lavapipe
// only: regenerate with `--update-goldens` on the reference host. Without a Vulkan device the test
// prints "font-family-golden: skipped".

#include "tessera/app/window.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_PLEX_REGULAR
#error "the font paths must name the fixture faces"
#endif
#ifndef TESSERA_FONT_FAMILY_GOLDEN_DIR
#error "TESSERA_FONT_FAMILY_GOLDEN_DIR must point at tests/golden/gpu/font_family"
#endif

namespace {

using tessera::ui::Node;
using tessera::ui::PaintData;

constexpr std::uint32_t kWidth = 420;
constexpr std::uint32_t kHeight = 260;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "font-family-golden: " << message << "\n";
    }
    return condition;
}

// The labels hug their text (align-items: flex-start), so each box is as wide as the measurer says
// and its background shows any disagreement with the painted glyphs.
constexpr const char* kCss = R"(
.root { width: 420px; height: 260px; padding: 12px; gap: 6px; display: flex;
        flex-direction: column; align-items: flex-start; background-color: #ffffff; }
.label { font-size: 24px; font-weight: 700; color: #111827; background-color: #dbeafe; }
.display { font-family: "Phudu", sans-serif; }
.body { font-family: 'IBM Plex Sans', sans-serif; }
.fallback { font-family: "Not Loaded", Phudu; }
.code { font-family: monospace; }
.plain { font-weight: 700; }
.field { font-family: Phudu; font-size: 24px; font-weight: 700; width: 320px; color: #111827;
         border-width: 1px; border-color: #94a3b8; }
)";

struct Scene {
    Scene() {
        root.set_element_kind("View");
        root.set_class_name("root");
        add("Text", "label display", "Destinations 700");
        add("Text", "label body", "Destinations 700");
        add("Text", "label fallback", "Destinations 700");
        add("Text", "label code", "Destinations 700");
        add("Text", "label plain", "Destinations 700");
        add("TextInput", "field", "Destinations 700");
    }

    void add(const char* kind, const char* classes, const char* text) {
        auto owner = std::make_unique<Node>(next_id++);
        owner->set_element_kind(kind);
        owner->set_class_name(classes);
        PaintData data;
        data.kind = tessera::ui::PaintKind::Text;
        data.text = text;
        owner->set_paint_data(std::move(data));
        root.add_child(std::move(owner));
    }

    Node root{1};
    tessera::ui::NodeId next_id = 2;
};

std::vector<std::uint8_t> capture(bool with_phudu, bool& available) {
    Scene scene;
    tessera::app::CaptureOptions options;
    options.width = kWidth;
    options.height = kHeight;
    options.font_path = TESSERA_PLEX_REGULAR;
    options.extra_font_paths = {TESSERA_PLEX_BOLD, TESSERA_PLEX_MONO};
    if (with_phudu) {
        options.extra_font_paths.emplace_back(TESSERA_PHUDU);
    }
    const auto frame = tessera::app::capture_frame(
        scene.root, tessera::ui::style::compile_stylesheet(kCss), options);
    available = frame.has_value();
    return frame ? frame->rgba : std::vector<std::uint8_t>{};
}

bool check_golden(const std::vector<std::uint8_t>& pixels, bool update) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_FONT_FAMILY_GOLDEN_DIR) / "families.png";
    if (update) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(kWidth),
                                         static_cast<int>(kHeight), 4, pixels.data(),
                                         static_cast<int>(kWidth) * 4);
        tessera::testing::out() << "font-family-golden: wrote " << baseline.string() << "\n";
        return expect(wrote != 0, "baseline written");
    }
    int w = 0;
    int h = 0;
    int channels = 0;
    stbi_uc* decoded = stbi_load(baseline.string().c_str(), &w, &h, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        return expect(false, "cannot read baseline " + baseline.string());
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
    stbi_image_free(decoded);
    const auto diff = tessera::rendering::golden::compare_rgba(
        {kWidth, kHeight}, pixels, {static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h)},
        expected, 0);
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  "families matches the lavapipe baseline bit-exactly");
}

} // namespace

int main(int argc, char** argv) {
    bool update = false;
    for (int i = 1; i < argc; ++i) {
        update = update || std::string(argv[i]) == "--update-goldens";
    }
    bool available = false;
    const auto pixels = capture(true, available);
    if (!available) {
        tessera::testing::out() << "font-family-golden: skipped (Vulkan device unavailable)\n";
        return 0;
    }
    const auto without = capture(false, available);
    bool ok = expect(without != pixels, "registering the display face changes the frame");
    ok = check_golden(pixels, update) && ok;
    return ok ? 0 : 1;
}
