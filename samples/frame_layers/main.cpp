// SPDX-License-Identifier: MIT
//
// frame-layers: the sample for the app-facing underlay/overlay RHI hooks (ADR-146 landing 4, issue
// #1850). A window app registers an underlay that clears the frame target to an animated colour and
// copies a moving accent band under a simple C++ UI (an opaque card and a translucent panel), and
// an overlay that copies an accent marker on top of everything.
//
// Modes:
//   frame_layers                       visible animated window
//   frame_layers --hidden --frames 5   CI smoke: hidden window, five presented frames
//   frame_layers --capture shot.png    hidden window, one frozen frame, write a canonical-RGBA PNG
//   frame_layers --golden [FILE]       the deterministic lavapipe golden: two frozen phases, the
//                                      compositing assertions, and a compare with the committed
//                                      baseline (TESSERA_FRAME_LAYERS_GOLDEN)
//   frame_layers --golden --update-goldens  rewrite the baseline (lavapipe only)
//
// The window path needs a presentation surface (Xvfb in CI); without one the capture/golden modes
// print a skip line and exit 0.

#include "scene.hpp"
#include "stb_image.h"
#include "stb_image_write.h"
#include "tessera/app/window.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/runtime/config.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef TESSERA_SAMPLE_FONT
#define TESSERA_SAMPLE_FONT "tests/fixtures/fonts/NotoSans-Regular.ttf"
#endif
#ifndef TESSERA_FRAME_LAYERS_GOLDEN
#define TESSERA_FRAME_LAYERS_GOLDEN "tests/golden/gpu/frame_layers.png"
#endif

namespace {

namespace app = tessera::app;
namespace rhi = tessera::rendering::rhi;
namespace golden = tessera::rendering::golden;
using tessera::app::CapturedFrame;

constexpr std::uint32_t kPresentAttempts = 400;
constexpr std::uint32_t kBaselineTolerance = 1;
constexpr double kBaselineMismatchBudget = 0.001;

struct Args {
    std::string capture;
    std::string golden;
    std::string font = TESSERA_SAMPLE_FONT;
    int frames = 0;
    bool windowed = true;
    bool hidden = false;
    bool update_goldens = false;
};

std::array<std::uint8_t, 4> pixel_at(const CapturedFrame& frame, std::uint32_t x, std::uint32_t y) {
    if (x >= frame.width || y >= frame.height) {
        return {0, 0, 0, 0};
    }
    const std::size_t index =
        (static_cast<std::size_t>(y) * frame.width + static_cast<std::size_t>(x)) * 4U;
    return {frame.rgba[index], frame.rgba[index + 1], frame.rgba[index + 2], frame.rgba[index + 3]};
}

std::array<int, 3> color_bytes(rhi::Color color) {
    const auto channel = [](float value) {
        const float clamped = value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
        return static_cast<int>(std::lround(clamped * 255.0f));
    };
    return {channel(color.r), channel(color.g), channel(color.b)};
}

int max_delta(const std::array<std::uint8_t, 4>& a, const std::array<std::uint8_t, 4>& b) {
    int delta = 0;
    for (int i = 0; i < 3; ++i) {
        delta = std::max(delta, std::abs(static_cast<int>(a[i]) - static_cast<int>(b[i])));
    }
    return delta;
}

int max_delta(const std::array<std::uint8_t, 4>& a, const std::array<int, 3>& b) {
    int delta = 0;
    for (int i = 0; i < 3; ++i) {
        delta = std::max(delta, std::abs(static_cast<int>(a[i]) - b[i]));
    }
    return delta;
}

// The persistent frame target carries the swapchain's channel order. The underlay clears pixel
// (4,4) to `base`, whose red is below its blue, so a captured red above its blue means the bytes
// are BGRA; swap them once so every capture and the committed baseline are canonical RGBA.
void normalize_channel_order(CapturedFrame& frame) {
    if (frame.width < 8 || frame.height < 8) {
        return;
    }
    const std::size_t index = (static_cast<std::size_t>(4) * frame.width + 4U) * 4U;
    if (static_cast<int>(frame.rgba[index]) - static_cast<int>(frame.rgba[index + 2]) <= 8) {
        return;
    }
    for (std::size_t i = 0; i + 3 < frame.rgba.size(); i += 4) {
        std::swap(frame.rgba[i], frame.rgba[i + 2]);
    }
}

// One environment variable, empty when unset (MSVC rejects std::getenv under /WX).
std::string env_value(const char* name) {
#if defined(_WIN32)
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0 || value == nullptr) {
        return {};
    }
    std::string out(value);
    std::free(value);
    return out;
#else
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string();
#endif
}

bool software_selected() {
    std::string icd = env_value("VK_ICD_FILENAMES");
    if (icd.empty()) {
        icd = env_value("VK_DRIVER_FILES");
    }
    return icd.find("lvp") != std::string::npos;
}

class Session {
public:
    Session(frame_layers::Scene& scene, const Args& args, bool animate) {
        app::WindowOptions options;
        options.title = "Tessera frame layers";
        options.width = frame_layers::kWidth;
        options.height = frame_layers::kHeight;
        options.visible = !args.hidden;
        options.font_path = args.font;
        options.blocking_font_load = args.hidden; // the scripted run pumps frame by frame
        // `always` keeps the readable persistent frame target that capture_frame_target() reads.
        options.runtime.frame_target = tessera::FrameTargetMode::Always;
        host_ = std::make_unique<app::WindowHost>(scene.root, frame_layers::stylesheet(), options);
        if (!host_->available()) {
            return;
        }
        state_.animate = animate;
        app::FrameLayerHook underlay;
        underlay.record = &frame_layers::underlay_record;
        underlay.wants_frame = &frame_layers::wants_frame;
        underlay.user = &state_;
        app::FrameLayerHook overlay;
        overlay.usage = app::FrameLayerUsage::TransferWrite;
        overlay.record = &frame_layers::overlay_record;
        overlay.wants_frame = &frame_layers::wants_frame;
        overlay.user = &state_;
        host_->set_underlay_hook(underlay);
        host_->set_overlay_hook(overlay);
    }

    ~Session() {
        // The hook's source targets belong to the host's device. Drain the submitted frames (the
        // readback submits and waits on the GPU) while the device is still alive, then release the
        // targets; otherwise their destructors would run after the host destroyed the device.
        if (available()) {
            try {
                (void)host_->capture_frame_target();
            } catch (...) {
                // A device loss during teardown still leaves the targets safe to release.
            }
            state_.band.reset();
            state_.marker.reset();
        }
    }

    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    [[nodiscard]] bool available() const {
        return host_ != nullptr && host_->available();
    }

    app::WindowHost& host() {
        return *host_;
    }
    frame_layers::LayerState& state() {
        return state_;
    }

    bool pump_until_presented() {
        const std::uint32_t before = host_->stats().presented;
        for (std::uint32_t attempt = 0; attempt < kPresentAttempts; ++attempt) {
            (void)host_->pump_once();
            if (host_->stats().presented > before) {
                return true;
            }
        }
        return false;
    }

    // One frozen frame at `phase`: a forced full repaint presents it, then the frame target is read
    // back and normalised to canonical RGBA.
    std::optional<CapturedFrame> capture_at(float phase) {
        state_.phase = phase;
        host_->host().request_full_repaint();
        if (!pump_until_presented()) {
            return std::nullopt;
        }
        std::optional<CapturedFrame> frame = host_->capture_frame_target();
        if (frame.has_value()) {
            normalize_channel_order(*frame);
        }
        return frame;
    }

private:
    // Declared before the state so the state (and the targets it owns) is destroyed first; the
    // destructor body also releases the targets explicitly while the device is alive.
    std::unique_ptr<app::WindowHost> host_;
    frame_layers::LayerState state_;
};

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "frame_layers: " << message << "\n";
    }
    return condition;
}

bool write_png(const std::string& path, const CapturedFrame& frame) {
    return stbi_write_png(path.c_str(), static_cast<int>(frame.width),
                          static_cast<int>(frame.height), 4, frame.rgba.data(),
                          static_cast<int>(frame.width) * 4) != 0;
}

bool compare_baseline(const CapturedFrame& frame, const std::string& path, bool update) {
    if (update) {
        if (!write_png(path, frame)) {
            return expect(false, "the baseline could not be written");
        }
        std::cout << "frame_layers: wrote " << path << "\n";
        return true;
    }
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* decoded = stbi_load(path.c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        return expect(false, ("cannot read the baseline " + path +
                              " (regenerate with --golden --update-goldens on lavapipe)")
                                 .c_str());
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U);
    stbi_image_free(decoded);
    const golden::ImageDiff diff = golden::compare_rgba(
        {frame.width, frame.height}, frame.rgba,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected,
        kBaselineTolerance);
    if (!golden::within_tolerance(diff, kBaselineMismatchBudget)) {
        std::cerr << "frame_layers: baseline mismatch (" << diff.mismatched << "/" << diff.pixels
                  << " pixels, max channel delta " << diff.max_channel_delta << ")\n";
        std::cerr << golden::golden_report_json(diff, path, kBaselineTolerance,
                                                kBaselineMismatchBudget)
                  << "\n";
        return false;
    }
    std::cout << "frame_layers: golden matches " << path << " ("
              << golden::golden_report_json(diff, path, kBaselineTolerance, kBaselineMismatchBudget)
              << ")\n";
    return true;
}

// The compositing assertions, all channel-order independent after normalisation. `a` is the low
// phase, `b` the high one. The opaque card must not change (the underlay is hidden under it); the
// background and the translucent panel must change (the underlay shows through them); the overlay
// marker is its own colour and was drawn last.
bool check_compositing(const frame_layers::Scene& scene, const CapturedFrame& a,
                       const CapturedFrame& b, float phase_a) {
    bool ok = true;
    // Background: the underlay's own clear, outside every UI child.
    const auto background_a = pixel_at(a, 4, 4);
    const auto background_b = pixel_at(b, 4, 4);
    ok = expect(max_delta(background_a, color_bytes(frame_layers::underlay_color(phase_a))) <= 12,
                "the underlay shows where the UI paints nothing") &&
         ok;
    ok = expect(max_delta(background_a, background_b) > 8,
                "the underlay animates between the two phases") &&
         ok;

    // Opaque card: the card colour, and identical across phases.
    const rhi::Rect card = scene.card->world_bounds();
    const auto card_a = pixel_at(a, static_cast<std::uint32_t>(card.x + card.width - 30.0f),
                                 static_cast<std::uint32_t>(card.y + card.height - 24.0f));
    const auto card_b = pixel_at(b, static_cast<std::uint32_t>(card.x + card.width - 30.0f),
                                 static_cast<std::uint32_t>(card.y + card.height - 24.0f));
    ok = expect(max_delta(card_a, color_bytes(frame_layers::kOpaqueCardColor)) <= 8,
                "the opaque UI card paints its own colour over the underlay") &&
         ok;
    ok =
        expect(max_delta(card_a, card_b) <= 4, "the underlay is hidden under the opaque UI card") &&
        ok;

    // Translucent panel: it changes with the underlay and is not the opaque card colour.
    const rhi::Rect panel = scene.panel->world_bounds();
    const auto panel_a = pixel_at(a, static_cast<std::uint32_t>(panel.x + panel.width - 30.0f),
                                  static_cast<std::uint32_t>(panel.y + panel.height - 24.0f));
    const auto panel_b = pixel_at(b, static_cast<std::uint32_t>(panel.x + panel.width - 30.0f),
                                  static_cast<std::uint32_t>(panel.y + panel.height - 24.0f));
    ok = expect(max_delta(panel_a, panel_b) > 6,
                "the underlay shows through the translucent UI panel") &&
         ok;
    ok = expect(max_delta(panel_a, color_bytes(frame_layers::kOpaqueCardColor)) > 12,
                "the translucent panel is not the opaque card colour") &&
         ok;

    // Overlay: the accent marker, drawn after the UI, keeps its own colour.
    const auto marker =
        pixel_at(a, a.width - frame_layers::kMarker / 2U - 10U, frame_layers::kMarker / 2U + 10U);
    ok = expect(max_delta(marker, color_bytes(frame_layers::kMarkerColor)) <= 12,
                "the overlay marker draws on top of the UI and the underlay") &&
         ok;
    return ok;
}

int run_windowed(frame_layers::Scene& scene, const Args& args) {
    Session session(scene, args, /*animate=*/true);
    if (!session.available()) {
        std::cout << "frame_layers: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    const tessera::app::WindowFrameStats stats =
        session.host().run(static_cast<std::uint32_t>(args.frames));
    const frame_layers::LayerState& state = session.state();
    std::cout << "frame_layers: frames=" << stats.frames << " presented=" << stats.presented
              << " underlay=" << state.underlay_calls << " overlay=" << state.overlay_calls << "\n";
    if (args.frames > 0 && stats.frames == 0) {
        std::cerr << "frame_layers: no frame was rendered\n";
        return 1;
    }
    return 0;
}

int run_capture(frame_layers::Scene& scene, const Args& args) {
    Session session(scene, args, /*animate=*/false);
    if (!session.available()) {
        std::cout << "frame_layers: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    const std::optional<CapturedFrame> frame = session.capture_at(0.35f);
    if (!frame.has_value()) {
        std::cout << "frame_layers: skipped (no readable frame target)\n";
        return 0;
    }
    if (!write_png(args.capture, *frame)) {
        std::cerr << "frame_layers: failed to write " << args.capture << "\n";
        return 1;
    }
    std::cout << "frame_layers: captured " << args.capture << " (" << frame->width << "x"
              << frame->height << ")\n";
    return 0;
}

int run_golden(frame_layers::Scene& scene, const Args& args) {
    if (!software_selected()) {
        std::cout << "frame_layers: skipped (golden needs the lavapipe software Vulkan device)\n";
        return 0;
    }
    Session session(scene, args, /*animate=*/false);
    if (!session.available()) {
        std::cout << "frame_layers: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    constexpr float kPhaseA = 0.15f;
    constexpr float kPhaseB = 0.65f;
    const std::optional<CapturedFrame> a = session.capture_at(kPhaseA);
    const std::optional<CapturedFrame> b = session.capture_at(kPhaseB);
    if (!a.has_value() || !b.has_value()) {
        std::cout << "frame_layers: skipped (no readable frame target)\n";
        return 0;
    }
    if (!check_compositing(scene, *a, *b, kPhaseA)) {
        return 1;
    }
    // The frozen hooks never ask for a frame, so the settled window must keep presenting nothing:
    // the issue's idle clause, asserted on the registered-but-idle hook itself.
    const std::uint32_t settled = session.host().stats().presented;
    for (int iteration = 0; iteration < 16; ++iteration) {
        (void)session.host().pump_once();
    }
    if (!expect(session.host().stats().presented == settled,
                "a registered but non-requesting hook presents nothing")) {
        return 1;
    }
    const std::string baseline =
        args.golden.empty() ? std::string(TESSERA_FRAME_LAYERS_GOLDEN) : args.golden;
    if (!compare_baseline(*a, baseline, args.update_goldens)) {
        return 1;
    }
    std::cout << "frame_layers: ok\n";
    return 0;
}

Args parse_args(int argc, char** argv) {
    Args args;
    for (int index = 1; index < argc; ++index) {
        const std::string arg = argv[index];
        if (arg == "--capture" && index + 1 < argc) {
            args.capture = argv[++index];
            args.windowed = false;
        } else if (arg == "--golden" && index + 1 < argc && argv[index + 1][0] != '-') {
            args.golden = argv[++index];
            args.windowed = false;
        } else if (arg == "--golden") {
            args.windowed = false;
        } else if (arg == "--update-goldens") {
            args.update_goldens = true;
            args.windowed = false;
        } else if (arg == "--font" && index + 1 < argc) {
            args.font = argv[++index];
        } else if (arg == "--frames" && index + 1 < argc) {
            args.frames = std::stoi(argv[++index]);
        } else if (arg == "--hidden") {
            args.hidden = true;
        } else if (arg == "--windowed") {
            args.windowed = true;
        } else if (arg == "--help" || arg == "-h") {
            std::cout << "usage: frame_layers [--windowed] [--hidden] [--frames N]\n"
                         "                    [--capture out.png]\n"
                         "                    [--golden [FILE]] [--update-goldens]\n"
                         "                    [--font path]\n";
            std::exit(0);
        } else {
            std::cerr << "frame_layers: unknown argument " << arg << "\n";
            std::exit(2);
        }
    }
    return args;
}

} // namespace

int main(int argc, char** argv) {
    const Args args = parse_args(argc, argv);
    frame_layers::Scene scene;
    if (!args.capture.empty()) {
        return run_capture(scene, args);
    }
    if (!args.golden.empty() || !args.windowed) {
        return run_golden(scene, args);
    }
    return run_windowed(scene, args);
}
