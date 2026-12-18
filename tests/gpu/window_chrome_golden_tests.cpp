// SPDX-License-Identifier: MIT
//
// WindowChrome goldens (docs/specs/window-chrome-v1.md section 8.1, ADR-044): the framework title
// bar drawn by the engine over its own content area, in the light and dark scheme, at rest,
// maximized (restore glyph), with the close and minimise controls hot, with a blurred window, and
// with the title blank (the critical font not ready at P2). Each image is compared with a committed
// lavapipe baseline in tests/golden/baseline/window_chrome/; a machine without lavapipe (or without
// Vulkan) prints a skip line. Regenerate on a software device only (ADR-009):
//
//     window_chrome_golden_tests --update-goldens

#include "tessera/app/host.hpp"
#include "tessera/app/window_chrome.hpp"
#include "tessera/harness/frame_capture.hpp"
#include "tessera/harness/frame_check.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif
#ifndef TESSERA_CHROME_GOLDEN_DIR
#error "TESSERA_CHROME_GOLDEN_DIR must point at tests/golden/baseline/window_chrome"
#endif

namespace {

using namespace tessera;
using namespace tessera::harness;

constexpr std::uint32_t kWidth = 360;
constexpr std::uint32_t kHeight = 96;

int failures = 0;
int checked = 0;
int skipped = 0;
bool update_goldens = false;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "window_chrome_golden: " << message << "\n";
        ++failures;
    }
    return condition;
}

// Keeps frame.png, the diff and the compare report of a failing case for review.
class DirectorySink final : public ArtifactSink {
public:
    explicit DirectorySink(std::filesystem::path dir)
        : dir_(std::move(dir)) {}

    std::expected<void, ProtocolError> write(std::string_view path,
                                             std::string_view bytes) override {
        std::error_code ec;
        std::filesystem::create_directories(dir_, ec);
        std::ofstream out(dir_ / std::string(path), std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        return {};
    }

private:
    std::filesystem::path dir_;
};

struct Case {
    const char* name;
    bool dark;
    bool maximized = false;
    bool focused = true;
    std::uint8_t hot = 0; // CaptionRegionKind + 1
    bool title_ready = true;
};

constexpr std::uint8_t kHotMinimize =
    static_cast<std::uint8_t>(hal::CaptionRegionKind::Minimize) + 1U;
constexpr std::uint8_t kHotClose = static_cast<std::uint8_t>(hal::CaptionRegionKind::Close) + 1U;

const Case kCases[] = {
    {"light_rest", false},
    {"dark_rest", true},
    {"light_maximized", false, true},
    {"dark_maximized", true, true},
    {"light_hot_close", false, false, true, kHotClose},
    {"dark_hot_minimize", true, false, true, kHotMinimize},
    {"light_blurred", false, false, false},
    {"dark_no_title", true, false, true, 0, false},
};

void run_case(const Case& test) {
    ui::Node root(1);
    root.set_element_kind("View");
    root.set_inline_style_text("background-color", test.dark ? "#101418" : "#ffffff");
    // The app's own content, below the bar: proves the content area starts under the title bar.
    ui::Node& content = root.add_child(std::make_unique<ui::Node>(2));
    content.set_element_kind("Text");
    content.set_inline_style_text("padding", "8px");
    content.set_inline_style_text("color", test.dark ? "#e6e6e6" : "#111111");
    ui::PaintData text;
    text.kind = ui::PaintKind::Text;
    text.text = "App content";
    content.set_paint_data(std::move(text));

    app::CaptureOptions options;
    options.width = kWidth;
    options.height = kHeight;
    options.font_path = TESSERA_TEST_FONT;
    options.configure_host = [&test](app::AppHost& host) {
        app::WindowChromeOptions bar;
        bar.title = "Tessera Notes";
        bar.record.background =
            test.dark ? hal::ChromeColor{16, 20, 24} : hal::ChromeColor{255, 255, 255};
        bar.record.foreground =
            test.dark ? hal::ChromeColor{230, 230, 230} : hal::ChromeColor{17, 17, 17};
        bar.record.scheme = test.dark ? hal::ChromeScheme::Dark : hal::ChromeScheme::Light;
        bar.title_ready = test.title_ready;
        (void)host.mount_window_chrome(std::move(bar));
        hal::WindowMetrics metrics;
        metrics.logical_width = kWidth;
        metrics.logical_height = kHeight;
        metrics.physical_width = kWidth;
        metrics.physical_height = kHeight;
        metrics.maximized = test.maximized;
        metrics.focused = test.focused;
        metrics.caption_hot = test.hot;
        host.set_window_metrics(metrics);
    };

    const std::string name = test.name;
    auto frame = capture_scene_frame(CompareMode::Golden, root, "", options, {});
    if (!frame) {
        if (frame.error().unavailable()) {
            ++skipped;
            return;
        }
        expect(false, name + ": capture failed with a render error");
        return;
    }
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_CHROME_GOLDEN_DIR) / (name + ".png");
    DirectorySink sink(std::filesystem::path("window-chrome-golden-artifacts") / name);
    FrameCheckRequest request;
    request.mode = CompareMode::Golden;
    request.baseline_path = baseline.string();
    request.update_baseline = update_goldens;
    // Text antialiasing rounds differently across lavapipe/LLVM revisions: the small budget the
    // batched2d text goldens use (docs/specs/golden-tests-v1.md section 1).
    request.policy = ComparePolicy{1, 0.001};
    const auto result = check_frame(*frame, request, sink);
    ++checked;
    if (!result) {
        expect(false, name + ": frame check failed: " + result.error().message);
    } else if (update_goldens) {
        expect(result->baseline_updated || result->compare.passed(),
               name + ": matches or rewrote the committed baseline");
    } else {
        expect(result->ok(), name + ": the capture matches its baseline");
    }
}

} // namespace

int main(int argc, char** argv) {
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == "--update-goldens") {
            update_goldens = true;
            continue;
        }
        tessera::testing::err() << "window_chrome_golden: unknown argument " << argv[index] << "\n";
        return 2;
    }
    for (const Case& test : kCases) {
        run_case(test);
    }
    if (failures != 0) {
        tessera::testing::err() << "window_chrome_golden: " << failures << " failure(s)\n";
        return 1;
    }
    if (checked == 0) {
        tessera::testing::out() << "window_chrome_golden: skipped (no lavapipe or Vulkan device)\n";
        return 0;
    }
    tessera::testing::out() << "window_chrome_golden: ok (" << checked << " frames)\n";
    return 0;
}
