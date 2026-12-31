// SPDX-License-Identifier: MIT
//
// Live media values in a built component (issue #631, #692): the app writes no wiring, and a
// resize, a color-scheme or a reduced-motion change reaches `useMediaQuery`, `useBreakpoint`,
// `useReducedMotion` and the effects that list them.

#include "Media.hpp"
#include "tessera/app/host.hpp"
#include "tessera/hal/appearance.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <string>
#include <string_view>

namespace {

int failures = 0;

void collect(const tessera::ui::Node& node, std::string& out) {
    if (!node.visible()) {
        return;
    }
    if (node.paint_data().has_value() && !node.paint_data()->text.empty()) {
        out += (out.empty() ? "" : "|") + node.paint_data()->text;
    }
    for (const auto& child : node.children()) {
        collect(*child, out);
    }
}

void expect_screen(const tessera::ui::Node& root, std::string_view expected, const char* what) {
    std::string actual;
    collect(root, actual);
    if (actual != expected) {
        tessera::testing::err() << "codegen_media_query: " << what << ": expected " << expected
                                << ", got " << actual << "\n";
        ++failures;
    }
}

tessera::hal::AppearancePreference dark_and_still() {
    tessera::hal::AppearancePreference appearance;
    appearance.color_scheme = tessera::hal::ColorSchemePreference::Dark;
    appearance.reduced_motion = true;
    return appearance;
}

constexpr std::string_view kPhone = "narrow|light|bp=compact|moving|seen=narrow|size=compact";
constexpr std::string_view kDesktop =
    "wide|light|bp=expanded|moving|seen=wide|size=expanded|child-big";

void resize_scheme_and_motion_reach_the_component() {
    tessera::testing::TestApp app;
    demo::Media media;
    app.mount(media);
    const auto settle = [&] { app.pump_ticks(3); };
    settle();
    expect_screen(app.root(), kPhone, "a 390 px window");

    app.host().resize(1000.0f, 800.0f, 1.0f);
    settle();
    expect_screen(app.root(), kDesktop, "resized wide: the child mounts at the live value");

    app.host().set_appearance(dark_and_still());
    settle();
    expect_screen(app.root(), "wide|dark|bp=expanded|still|seen=wide|size=expanded-still|child-big",
                  "the scheme and reduced motion changed");

    app.host().resize(700.0f, 800.0f, 1.0f);
    settle();
    expect_screen(app.root(), "wide|dark|bp=medium|still|seen=wide|size=medium-still|child-small",
                  "a resize the child's query crosses");

    app.host().resize(390.0f, 844.0f, 1.0f);
    settle();
    expect_screen(app.root(), "narrow|dark|bp=compact|still|seen=narrow|size=compact-still",
                  "narrow again");
    media.unmount();
}

// The order a generated window app uses: the component joins its scheduler before a host exists.
void a_host_bound_after_the_component_pushes_the_current_values() {
    tessera::ui::Node root(1);
    tessera::ui::UpdateScheduler scheduler;
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    demo::Media media;
    media.build(root);
    media.mount();
    media.attach_scheduler(scheduler);
    {
        tessera::app::HostConfig config;
        config.width = 1000.0f;
        config.height = 800.0f;
        tessera::app::AppHost host(root, tessera::ui::style::compile_stylesheet(""), loop, config);
        host.set_update_scheduler(&scheduler);
        for (int frame = 0; frame < 3; ++frame) {
            (void)host.begin_frame(1.0 / 60.0);
            host.end_frame();
        }
        expect_screen(root, kDesktop, "the first frames of a 1000 px window");
    }
    // The window is gone and the component outlives it: nothing dangles.
    media.unmount();
    media.detach_scheduler(scheduler);
}

} // namespace

int main() {
    resize_scheme_and_motion_reach_the_component();
    a_host_bound_after_the_component_pushes_the_current_values();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "codegen_media_query: ok\n";
    return 0;
}
