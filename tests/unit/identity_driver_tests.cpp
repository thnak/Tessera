// SPDX-License-Identifier: MIT

// The app identity driver and the SVG rendering of the default mark (tools/identity): pixels of the
// shipped mark at 16, 32 and 256 px, contrast on light and dark backgrounds, and the whole
// project -> files path including --check and the refusal to write on error. The pixel checks need
// the ThorVG-backed rasterizer; a build without it (the Windows lane pins it OFF) says so and runs
// the rest.

#include "app_identity.hpp"
#include "app_identity_emit.hpp"
#include "icon_render.hpp"
#include "identity_driver.hpp"
#include "identity_test_support.hpp"
#include "tessera/harness/image_compare.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;
namespace id = tessera::identity;
namespace harness = tessera::harness;
using identity_test::check;
using identity_test::contains;

namespace {

bool g_update = false;

harness::RgbaImage decode(const std::string& png) {
    const std::vector<std::uint8_t> bytes(png.begin(), png.end());
    auto image = harness::decode_png(bytes);
    check(image.has_value(), "the png decodes");
    return image ? std::move(*image) : harness::RgbaImage{};
}

struct Pixel {
    int r, g, b, a;
};

Pixel at(const harness::RgbaImage& image, std::uint32_t x, std::uint32_t y) {
    const std::size_t i = (static_cast<std::size_t>(y) * image.width + x) * 4U;
    return {image.rgba[i], image.rgba[i + 1], image.rgba[i + 2], image.rgba[i + 3]};
}

bool near_color(Pixel p, int r, int g, int b, int tolerance) {
    return p.a > 250 && std::abs(p.r - r) <= tolerance && std::abs(p.g - g) <= tolerance &&
           std::abs(p.b - b) <= tolerance;
}

double channel_luminance(double c) {
    c /= 255.0;
    return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

// WCAG relative luminance of `p` composited over an opaque background.
double luminance_over(Pixel p, int bg_r, int bg_g, int bg_b) {
    const double a = p.a / 255.0;
    const double r = p.r * a + bg_r * (1 - a);
    const double g = p.g * a + bg_g * (1 - a);
    const double b = p.b * a + bg_b * (1 - a);
    return 0.2126 * channel_luminance(r) + 0.7152 * channel_luminance(g) +
           0.0722 * channel_luminance(b);
}

double contrast(double l1, double l2) {
    return (std::max(l1, l2) + 0.05) / (std::min(l1, l2) + 0.05);
}

void test_default_mark_pixels() {
    const std::string svg(id::default_icon_svg());
    check(svg.size() < 2048, "the default mark is under 2 KB");
    const auto p16 = id::render_svg_png(svg, 16);
    const auto p32 = id::render_svg_png(svg, 32);
    const auto p256 = id::render_svg_png(svg, 256);
    check(p16 && p32 && p256, "the default mark renders at 16, 32 and 256");
    if (!p16 || !p32 || !p256) {
        return;
    }
    check(*p16 == *id::render_svg_png(svg, 16) && *p256 == *id::render_svg_png(svg, 256),
          "rendering is deterministic: two runs give the same bytes");
    const harness::RgbaImage i16 = decode(*p16);
    const harness::RgbaImage i32 = decode(*p32);
    const harness::RgbaImage i256 = decode(*p256);
    check(i16.width == 16 && i16.height == 16 && i256.width == 256 && i256.height == 256, "sizes");

    // The four tiles are separate colours at 16 px: the mark still reads as a mosaic.
    check(near_color(at(i16, 5, 5), 0x5B, 0x8D, 0xEF, 40), "16 px: top-left tile is blue");
    check(near_color(at(i16, 11, 5), 0xF4, 0xB9, 0x42, 40), "16 px: top-right tile is amber");
    check(near_color(at(i16, 5, 11), 0x3C, 0xC8, 0xA0, 40), "16 px: bottom-left tile is green");
    check(near_color(at(i16, 11, 11), 0xEF, 0x6F, 0x6C, 60), "16 px: the turned tile is coral");
    check(at(i16, 0, 0).a < 64 && at(i256, 0, 0).a == 0, "the rounded corner is transparent");
    check(near_color(at(i256, 128, 128), 0x1E, 0x2A, 0x44, 40) || at(i256, 128, 128).a > 250,
          "256 px: the centre gap is the opaque base");
    check(near_color(at(i256, 80, 80), 0x5B, 0x8D, 0xEF, 8), "256 px: tile colour is exact");

    // The base carries its own border, so the mark separates from a light and a dark page.
    const Pixel edge = at(i256, 3, 128);
    check(edge.a > 250, "256 px: the border is opaque");
    check(contrast(luminance_over(edge, 14, 17, 22), 0.0057) >= 3.0,
          "the border reads on a dark page (3:1)");
    check(contrast(luminance_over(edge, 255, 255, 255), 1.0) >= 3.0,
          "the border reads on a light page (3:1)");

    identity_test::check_golden("default-icon-32.png", *p32, g_update);
    if (!g_update) {
        const harness::RgbaImage golden = decode(identity_test::read_file(
            fs::path(TESSERA_IDENTITY_GOLDEN_DIR) / "default-icon-32.png"));
        check(golden.width == 32 && golden.rgba == i32.rgba,
              "32 px pixels equal the golden exactly");
    }
}

fs::path project(const fs::path& work, std::string_view name, std::string_view app_extra,
                 std::string_view window = "") {
    const fs::path root = identity_test::fresh_dir(work / std::string(name));
    identity_test::write_file(
        root / "tessera.json",
        R"({"schemaVersion":2,"app":{"name":"demo-app","version":"2.0.1","entry":"ui/App.tsx","namespace":"demo_app",)" +
            std::string(app_extra) + R"("targets":["linux"],"renderer":"vulkan"})" +
            std::string(window) + "}");
    return root;
}

bool has_file(const id::GenerateResult& result, std::string_view path) {
    return std::any_of(result.files.begin(), result.files.end(),
                       [&](const id::OutFile& f) { return f.path == path; });
}

std::string file_bytes(const id::GenerateResult& result, std::string_view path) {
    for (const id::OutFile& f : result.files) {
        if (f.path == path) {
            return f.bytes;
        }
    }
    return {};
}

void test_driver(const fs::path& work) {
    const bool pixels = id::render_available();
    const fs::path root = project(work, "default", R"("id":"com.acme.demo",)");
    const fs::path out = identity_test::fresh_dir(work / "default-out");
    id::GenerateOptions options{root, out, {}, false};
    const id::GenerateResult result = id::generate_identity(options);
    check(result.ok(), "the default mark generates for every platform");
    check(has_file(result, "linux/com.acme.demo.desktop") &&
              has_file(result, "web/manifest.webmanifest") && has_file(result, "windows/app.rc") &&
              has_file(result, "cpp/app_identity.g.hpp") && has_file(result, "macos/Info.plist") &&
              has_file(result, "android/AndroidManifest.xml"),
          "the text files are always written");
    check(contains(file_bytes(result, "linux/com.acme.demo.desktop"), "Name=Demo App\n"),
          "displayName defaults to the title-cased project name");
    check(contains(file_bytes(result, "cpp/app_identity.g.hpp"), "kWindowTitle = \"Demo App\""),
          "window.title defaults to displayName");
    check(identity_test::read_file(out / "windows/app.rc") == file_bytes(result, "windows/app.rc"),
          "the files are written under --out");
    if (pixels) {
        check(has_file(result, "windows/app.ico") && has_file(result, "macos/AppIcon.icns") &&
                  has_file(result, "linux/icons/hicolor/256x256/apps/com.acme.demo.png") &&
                  has_file(result, "linux/icons/hicolor/scalable/apps/com.acme.demo.svg"),
              "the icon files are rendered");
        const harness::RgbaImage big =
            decode(file_bytes(result, "linux/icons/hicolor/256x256/apps/com.acme.demo.png"));
        check(big.width == 256 && big.height == 256, "the 256 px theme icon is 256 x 256");
        check(file_bytes(result, "linux/icons/hicolor/scalable/apps/com.acme.demo.svg") ==
                  id::default_icon_svg(),
              "the scalable entry is the master");
        check(file_bytes(result, "web/favicon.ico").size() > 6 &&
                  file_bytes(result, "web/favicon.ico")[4] == 3,
              "favicon.ico holds 16, 32 and 48");
    } else {
        std::puts("identity_driver: no SVG rasterizer in this build; pixel checks skipped");
        check(!has_file(result, "windows/app.ico") && id::has_errors(result.diagnostics) == false,
              "without a rasterizer the icon files are left out with a warning");
    }

    // --check: clean, then a stale file, then a missing one.
    options.check_only = true;
    check(id::generate_identity(options).ok(), "check passes on fresh output");
    identity_test::write_file(out / "windows/app.manifest", "edited");
    const id::GenerateResult stale = id::generate_identity(options);
    check(!stale.ok() && stale.stale == std::vector<std::string>{"windows/app.manifest"},
          "check names the edited file");
    fs::remove(out / "windows/app.rc");
    check(id::generate_identity(options).stale.size() == 2, "check also names a missing file");

    // Platform filter.
    const fs::path only = identity_test::fresh_dir(work / "linux-only");
    const id::GenerateResult filtered =
        id::generate_identity(id::GenerateOptions{root, only, {id::Platform::Linux}, false});
    check(filtered.ok() && !has_file(filtered, "windows/app.rc") &&
              has_file(filtered, "linux/com.acme.demo.desktop"),
          "--platform limits the output");
}

void test_errors_write_nothing(const fs::path& work) {
    const fs::path out = identity_test::fresh_dir(work / "error-out");
    const id::GenerateResult bad_id =
        id::generate_identity({project(work, "bad-id", R"("id":"Not Valid",)"), out, {}, false});
    check(!bad_id.ok() && bad_id.files.empty() && fs::is_empty(out), "a bad id writes nothing");
    const id::GenerateResult missing = id::generate_identity(
        {project(work, "no-icon", R"("icon":"assets/nope.svg",)"), out, {}, false});
    check(!missing.ok() && fs::is_empty(out), "a missing icon writes nothing");
    check(std::any_of(missing.diagnostics.begin(), missing.diagnostics.end(),
                      [](const id::Diagnostic& d) { return d.code == "TESSERA_APP_ICON_MISSING"; }),
          "and says why");
    const id::GenerateResult none =
        id::generate_identity({work / "does-not-exist", out, {}, false});
    check(!none.ok() && none.diagnostics.front().code == "TESSERA_APP_CONFIG_MISSING",
          "no tessera.json");
}

void test_custom_icon(const fs::path& work) {
    if (!id::render_available()) {
        return;
    }
    const fs::path root = project(
        work, "custom",
        R"("id":"com.acme.demo","icon":{"svg":"assets/mark.svg","raster":{"16":"assets/16.png"}},)");
    identity_test::write_file(root / "assets/mark.svg",
                              "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 10 "
                              "10\"><rect width=\"10\" height=\"10\" fill=\"#FF0000\"/></svg>");
    harness::RgbaImage red;
    red.width = 16;
    red.height = 16;
    for (int i = 0; i < 16 * 16; ++i) {
        red.rgba.insert(red.rgba.end(), {255, 0, 0, 255});
    }
    const auto override_png = harness::encode_png(red);
    check(override_png.has_value(), "the override png encodes");
    identity_test::write_file(root / "assets/16.png", *override_png);
    const fs::path out = identity_test::fresh_dir(work / "custom-out");
    const id::GenerateResult result =
        id::generate_identity({root, out, {id::Platform::Linux}, false});
    check(result.ok(), "a custom master with a raster override generates");
    check(file_bytes(result, "linux/icons/hicolor/16x16/apps/com.acme.demo.png") == *override_png,
          "the 16 px override is copied byte for byte");
    const harness::RgbaImage rendered =
        decode(file_bytes(result, "linux/icons/hicolor/32x32/apps/com.acme.demo.png"));
    check(near_color(at(rendered, 16, 16), 255, 0, 0, 2),
          "other sizes are rendered from the custom master");
    check(file_bytes(result, "linux/icons/hicolor/scalable/apps/com.acme.demo.svg") ==
              identity_test::read_file(root / "assets/mark.svg"),
          "the scalable entry is the project's master");
}

} // namespace

int main(int argc, char** argv) {
    const fs::path work =
        argc > 1 ? fs::path(argv[1]) : fs::current_path() / "identity_driver_work";
    g_update = argc > 2 && std::string_view(argv[2]) == "--update-goldens";
    if (id::render_available()) {
        test_default_mark_pixels();
    }
    test_driver(work);
    test_errors_write_nothing(work);
    test_custom_icon(work);
    if (identity_test::g_failures != 0) {
        std::fprintf(stderr, "%d identity driver check(s) failed\n", identity_test::g_failures);
        return 1;
    }
    std::puts("identity_driver: all checks passed");
    return 0;
}
