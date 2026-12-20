// SPDX-License-Identifier: MIT
//
// `capture_frame`'s sheet selection, proven without a GPU (issue #1251): the capture rig builds its
// AppHost from a PreparedStyleSheet resolved against the capture rectangle, and `configure_host`
// is where a capture tool reads that host before the painted frame. The prepared form must answer
// `@media` for the capture width (420px: red) where a sheet compiled against the default 1280x720
// context answers wide (green) — so the sharp difference is the user's whole complaint. The pixels
// themselves are the GPU test's (`app_window_prepared_sheet`), which needs lavapipe; the
// resolution decision is deterministic and belongs here.

#include "tessera/app/host.hpp"
#include "tessera/app/window_capture.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>

namespace {

using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::style::prepare_stylesheet;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_capture_prepared_sheet: " << message << "\n";
        ++failures;
    }
}

// Wide: green #00ff00. Under 760px wide: red #ff0000. The default 1280x720 context the historical
// bug froze is wider than the breakpoint, so a frozen compiled sheet always answers green.
constexpr const char* kCss = ".probe { width: 100%; height: 100%; background-color: #00ff00; }\n"
                             "@media (max-width: 760px) { .probe { background-color: #ff0000; } }";

struct Fixture {
    Node root{1};
    Node* probe = nullptr;
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};

    Fixture() {
        auto probe_ptr = std::make_unique<Node>(2);
        probe = &root.add_child(std::move(probe_ptr));
        probe->set_element_kind("View");
        probe->set_class_name("probe");
    }
};

std::string computed_background(tessera::app::AppHost& host, const Node& node) {
    const tessera::ui::style::ComputedStyle style = host.styles().compute(node);
    const auto value = style.find("background-color");
    return value == nullptr ? std::string{} : std::string(*value);
}

// The same host `run_capture` builds for a capture: a HostConfig at the capture rectangle, and the
// sheet form the overload under test selected. Mirroring the rig here is what makes this test the
// deterministic half of the GPU test — the selection branch in `frame_capture.cpp` is one
// `get_if`, and this proves both arms resolve as documented.
void prepared_form_resolves_against_the_capture_size() {
    Fixture fixture;
    tessera::app::HostConfig config;
    config.width = 420.0f; // a narrow capture: the breakpoint rule must answer
    config.height = 200.0f;

    tessera::app::AppHost host(fixture.root, prepare_stylesheet(kCss), fixture.loop, config);
    (void)host.begin_frame(0.0);
    host.end_frame();
    check(host.media_context().viewport_width == 420.0,
          "the prepared capture host's media context is the capture width");
    check(computed_background(host, *fixture.probe) == "rgb(255, 0, 0)",
          "the prepared form resolves the narrow rule at a 420px capture");
    check(host.cascade_generation() == 1, "one construction, one cascade generation");

    // A resize across the breakpoint re-resolves the SAME prepared data — the behavior the
    // window overload exists for, at the host level this test can drive.
    host.resize(1000.0f, 200.0f, 1.0f);
    (void)host.begin_frame(1.0 / 60.0);
    host.end_frame();
    check(host.cascade_generation() == 2, "crossing the breakpoint re-resolves once");
    check(computed_background(host, *fixture.probe) == "rgb(0, 255, 0)",
          "and the wide rule is back after the crossing");
}

void compiled_form_keeps_its_frozen_answer() {
    Fixture fixture;
    tessera::app::HostConfig config;
    config.width = 420.0f;
    config.height = 200.0f;

    // The historical capture path: compiled against the default context, so the narrow capture
    // still paints the wide answer. Kept deliberately — the compiled overload is unchanged.
    tessera::app::AppHost host(fixture.root, compile_stylesheet(kCss), fixture.loop, config);
    (void)host.begin_frame(0.0);
    host.end_frame();
    check(computed_background(host, *fixture.probe) == "rgb(0, 255, 0)",
          "a compiled sheet keeps its frozen wide answer at a narrow capture");

    host.resize(1000.0f, 200.0f, 1.0f);
    (void)host.begin_frame(1.0 / 60.0);
    host.end_frame();
    check(host.cascade_generation() == 1,
          "a compiled sheet never re-resolves on a resize (the documented freeze)");
}

} // namespace

int main() {
    prepared_form_resolves_against_the_capture_size();
    compiled_form_keeps_its_frozen_answer();
    if (failures != 0) {
        tessera::testing::err() << "app_capture_prepared_sheet: " << failures
                                << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "app_capture_prepared_sheet: ok\n";
    return 0;
}
