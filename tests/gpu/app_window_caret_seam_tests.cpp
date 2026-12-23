// SPDX-License-Identifier: MIT
//
// The caret seam end to end (issue #1273): a generated-style component exposes no text runtimes to
// the host, so `WindowOptions::caret_active` / `caret_target` used to be unwired and a focused
// field painted a solid, never-blinking caret. `app::CaretSeam` now answers both by walking the
// scene tree and reading each field node's attached runtime (`Node::text_runtime`), which `attach`
// registered.
//
// This pins the driver path that the hands-on-`caret_target` test cannot: the app installs only the
// seam, focus moves between two fields, and the blink follows - each new field blinks and the old
// one stops. Deterministic (ManualClock, hidden window); skips without a backend or surface.

#include "tessera/app/caret_seam.hpp"
#include "tessera/app/host.hpp"
#include "tessera/app/window.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/text/edit_controller.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <thread>
#include <utility>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

using tessera::app::CaretSeam;
using tessera::app::WindowFrameStats;
using tessera::app::WindowHost;
using tessera::runtime::ManualClock;
using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::text::EditController;
using tessera::ui::text::TextInputRuntime;

bool pump_present(WindowHost& host) {
    for (int attempt = 0; attempt < 400; ++attempt) {
        if (host.pump_once()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

constexpr double kHalfPeriod = 0.5001;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_caret_seam: " << message << "\n";
    }
    return condition;
}

const tessera::ui::TextDecoration* published(Node& field) {
    const std::optional<PaintData>& data = field.paint_data();
    return data.has_value() && data->decoration().has_value() ? &*data->decoration() : nullptr;
}

// One text field: a focused-able node, its editor and its runtime, wired like a generated component
// wires them (`attach(node)` registers the runtime on the node).
struct Field {
    Node* node = nullptr;
    std::unique_ptr<EditController> editor;
    std::unique_ptr<TextInputRuntime> runtime;
};

Field make_field(Node& parent, tessera::ui::NodeId id) {
    Field field;
    auto node = std::make_unique<Node>(id);
    node->set_element_kind("Text");
    PaintData data;
    data.kind = tessera::ui::PaintKind::Text;
    data.text = "Hello";
    node->set_paint_data(std::move(data));
    field.node = &parent.add_child(std::move(node));
    field.editor = std::make_unique<EditController>();
    (void)field.editor->set_text("Hello");
    field.runtime = std::make_unique<TextInputRuntime>(*field.editor);
    field.runtime->attach(field.node);
    return field;
}

} // namespace

int main() {
    Node root(1);
    Field first = make_field(root, 2);
    Field second = make_field(root, 3);

    CaretSeam seam(root);
    ManualClock clock;
    tessera::app::WindowOptions options;
    options.title = "Tessera caret seam";
    options.width = 320;
    options.height = 200;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    options.clock = &clock;
    // The one line an app writes: both caret callbacks come from the seam.
    seam.install(options);

    WindowHost host(root, compile_stylesheet("Text { font-size: 16px; }"), options);
    if (!host.available()) {
        tessera::testing::out()
            << "app_window_caret_seam: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    const WindowFrameStats& stats = host.stats();

    // 0. No focus: the seam names no field, the caret is inactive, and the loop presents once at
    //    startup then idles. A focused field is what turns the blink on.
    if (!expect(seam.find() == nullptr, "no field holds focus at startup") ||
        !expect(!host.caret_visible(), "an unfocused tree has no visible caret") ||
        !expect(pump_present(host), "the startup iteration presents")) {
        return 1;
    }

    // 1. Focus the FIRST field by its pseudo state alone - the app never touches the options - and
    //    the seam finds it, activates the caret, and the published phase is visible.
    first.node->set_pseudo_state(tessera::ui::style::PseudoState::Focus);
    if (!expect(seam.find() == first.runtime.get(), "the seam finds the first focused field") ||
        !expect(pump_present(host), "the focus iteration presents") ||
        !expect(host.caret_visible(), "the seam activated the caret") ||
        !expect(stats.caret_blinks == 0, "a focus change is not a blink flip")) {
        return 1;
    }
    if (const auto* decoration = published(*first.node);
        !expect(decoration != nullptr && decoration->blink_phase >= 0.5F,
                "the first field publishes a visible phase")) {
        return 1;
    }

    // 2. The half-period flips the blink and the flip reaches the FIRST field's payload: the driver
    //    pushed the phase into the runtime the seam named.
    clock.advance(kHalfPeriod);
    if (!expect(pump_present(host), "the blink flip presents") ||
        !expect(!host.caret_visible(), "the caret hides after the half-period") ||
        !expect(stats.caret_blinks == 1, "one flip was counted")) {
        return 1;
    }
    if (const auto* decoration = published(*first.node);
        !expect(decoration != nullptr && decoration->blink_phase < 0.5F,
                "the hidden flip reached the first field")) {
        return 1;
    }

    // 3. Move focus to the SECOND field. The seam re-points the target within the same iteration,
    //    so the next flip's phase lands in the second field, not the first: this is the assertion
    //    that fails when the driver keeps a single fixed target. The old field keeps whatever phase
    //    it last held (the hidden one from step 2), untouched by the move.
    const auto* first_before = published(*first.node);
    if (!expect(first_before != nullptr, "the first field published before the move")) {
        return 1;
    }
    const float first_phase_before = first_before->blink_phase;
    first.node->set_pseudo_state(tessera::ui::style::PseudoState::None);
    second.node->set_pseudo_state(tessera::ui::style::PseudoState::Focus);
    if (!expect(seam.find() == second.runtime.get(),
                "the seam follows focus to the second field") ||
        !expect(pump_present(host), "the focus-move iteration presents")) {
        return 1;
    }
    if (const auto* decoration = published(*first.node);
        !expect(decoration != nullptr && decoration->blink_phase == first_phase_before,
                "the old field keeps its last phase after the move")) {
        return 1;
    }

    clock.advance(kHalfPeriod);
    if (!expect(pump_present(host), "the second field's first flip presents")) {
        return 1;
    }
    // The flip lands in the second field, not the first: this fails when the driver keeps the old
    // target, because then the first field would flip and the second would stay untouched.
    if (const auto* decoration = published(*second.node);
        !expect(decoration != nullptr && decoration->blink_phase != first_phase_before,
                "the flip after the move reached the second field")) {
        return 1;
    }
    if (const auto* decoration = published(*first.node);
        !expect(decoration != nullptr && decoration->blink_phase == first_phase_before,
                "the first field stays frozen after the move")) {
        return 1;
    }

    // 4. Blur everything: the seam names no field, the caret deactivates, and no further flip is
    //    counted however far the clock advances (an unfocused window idles).
    second.node->set_pseudo_state(tessera::ui::style::PseudoState::None);
    (void)pump_present(host);
    const std::uint32_t blinks_before = stats.caret_blinks;
    clock.advance(kHalfPeriod * 4.0);
    if (!expect(!host.caret_visible(), "blurring deactivates the caret")) {
        return 1;
    }
    if (!expect(host.pump_once() == false, "an unfocused window presents nothing") ||
        !expect(stats.caret_blinks == blinks_before, "an inactive blink never flips")) {
        return 1;
    }

    tessera::testing::out() << "app_window_caret_seam: ok (blinks=" << stats.caret_blinks << ")\n";
    return 0;
}
