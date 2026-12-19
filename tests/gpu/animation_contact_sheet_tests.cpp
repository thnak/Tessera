// SPDX-License-Identifier: MIT
//
// Lavapipe contact-sheet goldens for CSS animation and transition (issue #1312): fixed-instant
// frames of two small scenes tiled into one PNG each, so a failing cell names the instant.
//
//   motion   — the `samples/motion` scene (keyframes pulse on opacity/width, ease-in-out,
//              infinite alternate; a finite fade with a forwards fill; a toggle transition on a
//              class flip; a paused bar) at 0 / 25% / 50% / 100% of the pulse iteration, after
//              the fill, paused, and under reduced motion (host flag set in `configure_host`).
//   interp   — one row per interpolation kind the sheet does not cover: opacity keyframes,
//              background-color transition, transform translate+scale, gradient (opacity over a
//              linear-gradient), a steps() bar, a paused hold bar, a keyframed `box-shadow`
//              (issue #1731: carried by the paint-only interpolation sample, so it reaches paint
//              through the AppHost capture path) and a transitioned `box-shadow`, a keyframed
//              `clip-path` and `background-image` and `filter` (issue #1738: the rest of the
//              paint-only whitelist rides the same capture path), all 1 s linear forwards, at
//              0 / 25% / 50% / 100% and after the fill. The AppHost-path clip proof here is the
//              point: `clip_path_animation` pins the interpolator, this sheet pins paint capture.
//
// Each cell is a 160x120 frame of `capture_sequence` at 60 Hz (ManualClock, fixed steps, no
// wall clock). Goldens come from lavapipe only: regenerate with `--update-goldens`. Without a
// Vulkan device the test prints "animation-golden: skipped". No text is painted (glyph AA is
// the one known lavapipe-revision variance); every cell is flat fills, gradients and shadows.
//
// Honest limits (pinned by the goldens as painted today): the pulse's animated `width` does not
// move the painted edge through this capture path — opacity does — and the reduced-motion run
// shows the finite fade already snapped to its end value by frame 27 (the lane pins both facts
// rather than hiding them). Springs, cubic-bezier overshoot and transition supersession/reverse
// have unit coverage but no pixel cell here.

#include "tessera/app/window.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif
#ifndef TESSERA_ANIMATION_GOLDEN_DIR
#error "TESSERA_ANIMATION_GOLDEN_DIR must point at tests/golden/gpu/animation"
#endif

namespace {

using tessera::ui::Node;

constexpr std::uint32_t kCellW = 160;
constexpr std::uint32_t kCellH = 120;
constexpr double kStep = 1.0 / 60.0;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "animation-golden: " << message << "\n";
    }
    return condition;
}

struct Scene {
    Scene() {
        root.set_element_kind("View");
        root.set_class_name("root");
    }

    Node& add(Node& parent, const char* classes) {
        auto node = std::make_unique<Node>(next_id++);
        node->set_element_kind("View");
        node->set_class_name(classes);
        return parent.add_child(std::move(node));
    }

    void build(const std::vector<const char*>& classes) {
        for (const char* cls : classes) {
            Node& node = add(root, cls);
            if (std::string_view(cls) == "toggle" || std::string_view(cls) == "colour") {
                flippable = &node;
            }
            if (std::string_view(cls) == "shadownode") {
                shadow_flippable = &node;
            }
        }
    }

    Node root{1};
    tessera::ui::NodeId next_id = 2;
    // The class-flipped node (`toggle` on motion, `colour` on interp), or null.
    Node* flippable = nullptr;
    // The class-flipped `box-shadow` transition node (interp sheet, issue #1731), or null.
    Node* shadow_flippable = nullptr;
};

// The motion sheet mirrors `samples/motion/motion.css` (pulse 900 ms ease-in-out infinite
// alternate; the drawer/toggle colour transition) plus a finite forwards fade and a paused bar,
// which are the fixed instants the half-second loop cannot show. The toggle's class is flipped
// by `before_frame` at frame 0.
constexpr std::string_view kMotionCss = R"(
.root { background-color: #ffffff; }
.pulse { height: 12px; width: 48px; margin: 4px; background-color: #2f6fed;
         animation: pulse 900ms ease-in-out infinite alternate; }
.pausedbar { height: 12px; width: 48px; margin: 4px; background-color: #2f6fed;
             animation: pulse 900ms ease-in-out infinite alternate paused; }
.fade { width: 96px; height: 12px; margin: 4px; background-color: #0000ff;
        animation: fade 1s linear forwards; }
.toggle { width: 64px; height: 24px; margin: 4px; background-color: #2f6fed;
          transition: background-color 500ms linear; }
.toggle.on { background-color: #17479f; }
@keyframes pulse { from { opacity: 1; width: 48px; } to { opacity: 0.35; width: 96px; } }
@keyframes fade { from { opacity: 1; } to { opacity: 0; } }
@media (prefers-reduced-motion: reduce) { .pulse { animation: none; } }
)";

// Focused rows, each 1 s linear forwards unless noted. Painted layout in the 160x400 cell
// (measured, margins collapse; the root's definite height distributes the rows): opacity bar
// y 4..13, colour box y 22..56, mover y 64..91, gradient y 100..113, steps bar y 122..131,
// paused hold bar y 140..149, shadow card y ~175..215 (its shadow reaches x 24..76 at t=0 and
// x 44..96 at t=100%), shadow-transition card y ~235..275, clip card y 307..340,
// gradient-background bar y 349..362, filter card y 375..391. The cell is 160x400 for this sheet
// (`kInterpCellH`); the motion sheet keeps 160x120.
constexpr std::string_view kInterpCss = R"(
.root { background-color: #ffffff; }
.opbar { width: 96px; height: 12px; margin: 4px; background-color: #ff0000;
         animation: fade 1s linear forwards; }
.colour { width: 40px; height: 40px; margin: 4px; background-color: #ff0000;
          transition: background-color 500ms linear; }
.colour.on { background-color: #00ff00; }
.mover { width: 32px; height: 32px; margin: 4px; background-color: #22c55e;
         animation: slide 1s linear forwards; }
.grad { width: 96px; height: 16px; margin: 4px;
        background-image: linear-gradient(90deg, #ef4444 0%, #3b82f6 100%);
        animation: gradfade 1s linear forwards; }
.stepsbar { width: 96px; height: 12px; margin: 4px; background-color: #ff0000;
            animation: fade 1s steps(4) forwards; }
.hold { width: 96px; height: 12px; margin: 4px; background-color: #0000ff;
        animation: fade 1s linear forwards paused; }
.shadowcard { width: 40px; height: 40px; margin: 20px; background-color: #ffffff;
              box-shadow: 4px 0px 0px 0px #ff0000;
              animation: growshadow 1s linear forwards; }
.shadownode { width: 40px; height: 40px; margin: 20px; background-color: #ffffff;
              box-shadow: 4px 0px 0px 0px #ff0000;
              transition: box-shadow 1s linear; }
.shadownode.on { box-shadow: 24px 0px 0px 0px #0000ff; }
.clipcard { width: 40px; height: 40px; margin: 4px; background-color: #ff0000;
            animation: growclip 1s linear forwards; }
.gradbg { width: 96px; height: 16px; margin: 4px;
          background-image: linear-gradient(90deg, #ff0000 0%, #ff0000 100%);
          animation: gradbg 1s linear forwards; }
.filtercard { width: 20px; height: 20px; margin: 8px; background-color: #ff0000;
             animation: growblur 1s linear forwards; }
@keyframes growshadow { from { box-shadow: 4px 0px 0px 0px #ff0000; }
                        to { box-shadow: 24px 0px 0px 0px #0000ff; } }
@keyframes growclip { from { clip-path: inset(0px 0px 0px 0px); }
                      to { clip-path: inset(0px 20px 0px 20px); } }
@keyframes gradbg { from { background-image: linear-gradient(90deg, #ff0000 0%, #ff0000 100%); }
                    to { background-image: linear-gradient(90deg, #0000ff 0%, #0000ff 100%); } }
@keyframes growblur { from { filter: blur(0px); } to { filter: blur(10px); } }
@keyframes fade { from { opacity: 1; } to { opacity: 0; } }
@keyframes slide { from { transform: translateX(0px) scale(1); }
                   to { transform: translateX(48px) scale(1.5); } }
@keyframes gradfade { from { opacity: 0.2; } to { opacity: 1; } }
)";

struct Capture {
    bool available = false;
    std::vector<tessera::app::CapturedFrame> frames;
};

// Runs `frames` fixed-step frames of `root`; `before_frame` may flip a class (the caller's
// scene keeps the node pointer). Returns every painted frame in order.
Capture run_sequence(Node& root, std::string_view css, std::uint32_t frames, bool reduced_motion,
                     const std::function<void(std::uint32_t, Node&)>& before_frame,
                     std::uint32_t cell_h = kCellH) {
    Capture capture;
    tessera::app::CaptureOptions options;
    options.width = kCellW;
    options.height = cell_h;
    options.font_path = TESSERA_TEST_FONT;
    if (reduced_motion) {
        options.configure_host = [](tessera::app::AppHost& host) { host.set_reduced_motion(true); };
    }
    const auto produced = tessera::app::capture_sequence(
        root, tessera::ui::style::compile_stylesheet(css), options, frames, kStep,
        [&](std::uint32_t index) {
            if (before_frame) {
                before_frame(index, root);
            }
        },
        [&](const tessera::app::CapturedFrame& frame) { capture.frames.push_back(frame); });
    capture.available = produced.has_value();
    return capture;
}

// The interp sheet's cells are taller than the motion sheet's (the shadow, clip, gradient and
// filter rows need the height); every other sheet keeps `kCellH`.
constexpr std::uint32_t kInterpCellH = 400;

std::array<int, 3> sample(const tessera::app::CapturedFrame& frame, int x, int y) {
    const std::size_t at =
        (static_cast<std::size_t>(y) * frame.width + static_cast<std::size_t>(x)) * 4;
    return {frame.rgba[at], frame.rgba[at + 1], frame.rgba[at + 2]};
}

bool update_goldens = false;

// Tiles `cells` (each `kCellW` x `cell_h`) into one row PNG at `baseline` (or compares it
// bit-exactly, naming the first differing cell and its instant label).
bool check_sheet(const std::string& name, const std::vector<std::string>& labels,
                 const std::vector<const tessera::app::CapturedFrame*>& cells,
                 std::uint32_t cell_h = kCellH) {
    const std::uint32_t width = kCellW * static_cast<std::uint32_t>(cells.size());
    std::vector<std::uint8_t> sheet(static_cast<std::size_t>(width) * cell_h * 4, 0);
    for (std::size_t cell = 0; cell < cells.size(); ++cell) {
        const auto& rgba = cells[cell]->rgba;
        if (!expect(rgba.size() == static_cast<std::size_t>(kCellW) * cell_h * 4,
                    name + " cell " + labels[cell] + ": capture is one cell")) {
            return false;
        }
        for (std::uint32_t y = 0; y < cell_h; ++y) {
            std::copy(rgba.begin() + static_cast<std::ptrdiff_t>(y) * kCellW * 4,
                      rgba.begin() + static_cast<std::ptrdiff_t>(y + 1) * kCellW * 4,
                      sheet.begin() +
                          static_cast<std::ptrdiff_t>(
                              (static_cast<std::size_t>(y) * cells.size() + cell) * kCellW * 4));
        }
    }
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_ANIMATION_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote =
            stbi_write_png(baseline.string().c_str(), static_cast<int>(width),
                           static_cast<int>(cell_h), 4, sheet.data(), static_cast<int>(width) * 4);
        tessera::testing::out() << "animation-golden: wrote " << baseline.string() << "\n";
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
        {width, cell_h}, sheet, {static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h)},
        expected, 0);
    if (diff.mismatched != 0 || diff.size_mismatch) {
        for (std::size_t cell = 0; cell < cells.size(); ++cell) {
            bool same = true;
            for (std::uint32_t y = 0; y < cell_h && same; ++y) {
                for (std::uint32_t x = 0; x < kCellW && same; ++x) {
                    const std::size_t at = (static_cast<std::size_t>(y) * width +
                                            static_cast<std::uint32_t>(cell) * kCellW + x) *
                                           4;
                    same = at + 3 < expected.size() &&
                           std::equal(sheet.begin() + static_cast<std::ptrdiff_t>(at),
                                      sheet.begin() + static_cast<std::ptrdiff_t>(at) + 4,
                                      expected.begin() + static_cast<std::ptrdiff_t>(at));
                }
            }
            if (!same) {
                tessera::testing::err() << "animation-golden: " << name << " cell " << cell << " ("
                                        << labels[cell] << ") differs\n";
            }
        }
    }
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  name + " matches the lavapipe baseline bit-exactly");
}

const tessera::app::CapturedFrame* frame_at(const Capture& capture, std::size_t index) {
    return &capture.frames[index];
}

bool motion_sheet() {
    Scene scene;
    scene.build({"pulse", "pausedbar", "fade", "toggle"});
    Node* toggle = scene.flippable;
    const auto flip = [&](std::uint32_t index, Node&) {
        if (index == 0 && toggle != nullptr) {
            toggle->set_class_name("toggle on");
        }
    };
    // 115 frames at 60 Hz covers the pulse iteration (54), its mirror return (108) and the
    // finite fade's fill hold well past its 1 s end.
    const Capture run = run_sequence(scene.root, kMotionCss, 115, false, flip);
    if (!run.available) {
        return false;
    }
    const Capture reduced = run_sequence(scene.root, kMotionCss, 60, true, flip);
    if (!reduced.available || reduced.frames.size() < 41) {
        return expect(false, "the reduced-motion run produced its frames");
    }
    bool ok = true;
    // The paused bar never leaves its from-value: its centre is the brand blue at every cell.
    for (const std::size_t at : {std::size_t{0}, std::size_t{54}, std::size_t{114}}) {
        ok = expect(sample(run.frames[at], 20, 26) == std::array<int, 3>{47, 111, 237},
                    "motion: the paused bar holds its from-value") &&
             ok;
    }
    // The finite fade is gone (white) once its fill holds, and the pulse mirrors: frame 108
    // (t = 1.8 s, one full alternate round trip) shows the pulse colour of frame 0 contested by
    // the filled toggle and fade, so compare the pulse centre pixel only.
    ok = expect(sample(run.frames[75], 20, 44) == std::array<int, 3>{255, 255, 255},
                "motion: the forwards fill holds the fade's end value") &&
         ok;
    ok = expect(sample(run.frames[108], 20, 10) == sample(run.frames[0], 20, 10),
                "motion: the alternate pulse returns to its start colour after one round trip") &&
         ok;
    ok = expect(sample(run.frames[108], 20, 10) != sample(run.frames[54], 20, 10),
                "motion: the pulse extreme differs from its start") &&
         ok;
    // Reduced motion: by frame 40 the finite fade has snapped to its end value.
    ok = expect(sample(reduced.frames[40], 20, 44) == std::array<int, 3>{255, 255, 255},
                "motion: reduced motion settles the fade at its end value") &&
         ok;

    const std::vector<std::string> labels{"t=0s",       "t=25%",  "t=50%",         "t=100%",
                                          "after-fill", "paused", "reduced-motion"};
    const std::vector<const tessera::app::CapturedFrame*> cells{
        frame_at(run, 0),     // t = 0
        frame_at(run, 13),    // t = 25% of the 900 ms pulse iteration
        frame_at(run, 27),    // t = 50%
        frame_at(run, 54),    // t = 100% (pulse extreme; fade at 90%)
        frame_at(run, 75),    // after fill-forwards (fade held; toggle long done)
        frame_at(run, 30),    // paused bar frozen at its from-value (whole frame at 0.5 s)
        frame_at(reduced, 40) // reduced motion: settled end state
    };
    return check_sheet("motion", labels, cells) && ok;
}

bool interp_sheet() {
    Scene scene;
    scene.build({"opbar", "colour", "mover", "grad", "stepsbar", "hold", "shadowcard", "shadownode",
                 "clipcard", "gradbg", "filtercard"});
    Node* colour = scene.flippable;
    Node* shadow_node = scene.shadow_flippable;
    const auto flip_all = [&](std::uint32_t index, Node&) {
        if (index == 0 && colour != nullptr) {
            colour->set_class_name("colour on");
        }
        if (index == 0 && shadow_node != nullptr) {
            shadow_node->set_class_name("shadownode on");
        }
    };
    const Capture run = run_sequence(scene.root, kInterpCss, 80, false, flip_all, kInterpCellH);
    if (!run.available) {
        return false;
    }
    // Determinism: the same script twice gives the same bytes.
    Scene again_scene;
    again_scene.build({"opbar", "colour", "mover", "grad", "stepsbar", "hold", "shadowcard",
                       "shadownode", "clipcard", "gradbg", "filtercard"});
    Node* again_colour = again_scene.flippable;
    Node* again_shadow = again_scene.shadow_flippable;
    const Capture again = run_sequence(
        again_scene.root, kInterpCss, 80, false,
        [&](std::uint32_t index, Node&) {
            if (index == 0 && again_colour != nullptr) {
                again_colour->set_class_name("colour on");
            }
            if (index == 0 && again_shadow != nullptr) {
                again_shadow->set_class_name("shadownode on");
            }
        },
        kInterpCellH);
    bool ok = expect(again.available && again.frames.size() == run.frames.size(),
                     "interp: the repeat run produced its frames");
    if (ok) {
        for (std::size_t i = 0; i < run.frames.size() && ok; ++i) {
            ok = expect(run.frames[i].rgba == again.frames[i].rgba,
                        "interp: two runs of the same script are byte-identical") &&
                 ok;
        }
    }
    // Per-kind movement proofs at the sampled pixels (layout: see the CSS comment — the mover
    // has translated right by t=100%, so its start pixel is page white there). The shadow rows
    // are sampled at x=70 (inside the end shadow, outside the start shadow) so the proof fails
    // if the animated shadow never reaches paint (issue #1731).
    ok = expect(sample(run.frames[0], 20, 80) == std::array<int, 3>{34, 197, 94} &&
                    sample(run.frames[60], 20, 80) == std::array<int, 3>{255, 255, 255},
                "interp: the mover row moves between t=0 and t=100%") &&
         ok;
    ok = expect(sample(run.frames[0], 20, 106) != sample(run.frames[60], 20, 106),
                "interp: the gradient row changes between t=0 and t=100%") &&
         ok;
    // The paused hold bar is the from-value blue in the t=50% frame.
    ok = expect(sample(run.frames[30], 20, 144) == std::array<int, 3>{0, 0, 255},
                "interp: the paused hold bar stays at its from-value") &&
         ok;
    // Keyframed shadow (y centre of the shadowcard row): white at t=0 (the end reach is not
    // painted yet), solid blue at t=100% and after the fill.
    ok = expect(sample(run.frames[0], 70, 190) == std::array<int, 3>{255, 255, 255} &&
                    sample(run.frames[60], 70, 190) == std::array<int, 3>{0, 0, 255} &&
                    sample(run.frames[75], 70, 190) == std::array<int, 3>{0, 0, 255},
                "interp: the keyframed box-shadow animates through paint") &&
         ok;
    // Transitioned shadow (y centre of the shadownode row): the same instants.
    ok = expect(sample(run.frames[0], 70, 250) == std::array<int, 3>{255, 255, 255} &&
                    sample(run.frames[60], 70, 250) == std::array<int, 3>{0, 0, 255},
                "interp: the transitioned box-shadow animates through paint") &&
         ok;
    // Keyframed clip-path (issue #1738): the card starts fully visible (red at its left edge)
    // and the inset has eaten the edge by t=100%, so the same pixel reads page white.
    ok = expect(sample(run.frames[0], 6, 320) == std::array<int, 3>{255, 0, 0} &&
                    sample(run.frames[60], 6, 320) == std::array<int, 3>{255, 255, 255},
                "interp: the keyframed clip-path animates through paint") &&
         ok;
    // Animated background-image (issue #1738): the gradient stops blend red -> blue, so the bar's
    // centre pixel changes colour between t=0 and t=100%.
    ok = expect(sample(run.frames[0], 20, 355) != sample(run.frames[60], 20, 355),
                "interp: the animated background-image animates through paint") &&
         ok;
    // Animated filter (issue #1738): the blur halo spreads the card's red past its t=0 box, so a
    // pixel 20 px right of the card is page white at t=0 and tinted red by t=100%.
    ok = expect(sample(run.frames[0], 40, 383) == std::array<int, 3>{255, 255, 255} &&
                    sample(run.frames[60], 40, 383) != std::array<int, 3>{255, 255, 255},
                "interp: the animated filter animates through paint") &&
         ok;

    const std::vector<std::string> labels{"t=0s", "t=25%", "t=50%", "t=100%", "after-fill"};
    const std::vector<const tessera::app::CapturedFrame*> cells{
        frame_at(run, 0), frame_at(run, 15), frame_at(run, 30), frame_at(run, 60),
        frame_at(run, 75)};
    return check_sheet("interp", labels, cells, kInterpCellH) && ok;
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    // Probe first: one tiny sequence decides the skip, so a missing device never touches a sheet.
    Scene probe_scene;
    probe_scene.build({"pulse"});
    const Capture probe = run_sequence(probe_scene.root, kMotionCss, 1, false, {});
    if (!probe.available) {
        tessera::testing::out() << "animation-golden: skipped (Vulkan device unavailable)\n";
        return 0;
    }
    bool ok = motion_sheet();
    ok = interp_sheet() && ok;
    if (!ok) {
        tessera::testing::err() << "animation-golden: failure(s) above\n";
        return 1;
    }
    tessera::testing::out() << "animation-golden: ok\n";
    return 0;
}
