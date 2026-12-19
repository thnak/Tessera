// SPDX-License-Identifier: MIT
//
// `useReducedMotion()` end to end on the host (docs/specs/jsx-subset-v1.md section 7.1, issue
// #1316, ADR-090 decision 4): the flag the OS reports reaches
// `MediaContext::prefers_reduced_motion`, which is the one value `@media (prefers-reduced-motion:
// reduce)`, the animation clamp and the hook read, and the registered consumers hear about a change
// exactly once. Headless: ManualClock, no GPU.

#include "tessera/app/host.hpp"
#include "tessera/hal/appearance.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/responsive/environment_set.hpp"
#include "tessera/ui/responsive/media_query_match.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::ui::Node;
using tessera::ui::responsive::EnvironmentConsumer;
using tessera::ui::responsive::MediaQueryMatcher;

bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "reduced_motion_host: " << message << "\n";
    }
    return condition;
}

// Records every word the host pushes, so a test asserts the sequence rather than the final state.
struct Recorder {
    static void set(void* context, std::string_view value) {
        static_cast<Recorder*>(context)->values.emplace_back(value);
    }
    std::vector<std::string> values;
};

// One window: a root, a sheet, a manual clock. The pieces outlive the host.
struct Window {
    explicit Window(tessera::app::HostConfig config = {})
        : root(1),
          loop(clock) {
        auto sheet = tessera::ui::style::compile_stylesheet("* { width: 100%; }");
        host = std::make_unique<tessera::app::AppHost>(root, std::move(sheet), loop, config);
    }
    Node root;
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop;
    std::unique_ptr<tessera::app::AppHost> host;
};

// The CSS answer: the stylesheet's own evaluator over the host's own media context.
bool css_says_reduced(const Window& window) {
    MediaQueryMatcher reduce;
    (void)reduce.parse("(prefers-reduced-motion: reduce)");
    return reduce.matches(window.host->media_context());
}

int host_pushes_a_change_once() {
    Window window;
    Recorder recorder;
    window.host->environment_values().attach(
        EnvironmentConsumer{"reduced_motion", &Recorder::set, &recorder});

    if (!expect(!window.host->media_context().prefers_reduced_motion && !css_says_reduced(window),
                "motion is not reduced at startup")) {
        return 1;
    }
    window.host->set_reduced_motion(true);
    if (!expect(recorder.values == std::vector<std::string>{"true"},
                "reduced pushed `true` once") ||
        !expect(window.host->media_context().prefers_reduced_motion && css_says_reduced(window),
                "the media context, and so `@media`, moved with the flag")) {
        return 2;
    }
    // The same value again walks nothing.
    window.host->set_reduced_motion(true);
    if (!expect(recorder.values.size() == 1, "an unchanged flag pushes nothing")) {
        return 3;
    }
    window.host->set_reduced_motion(false);
    if (!expect(recorder.values.size() == 2 && recorder.values.back() == "false",
                "clearing the flag pushes `false`") ||
        !expect(!window.host->media_context().prefers_reduced_motion && !css_says_reduced(window),
                "the media context cleared with it")) {
        return 4;
    }
    return 0;
}

int the_flag_survives_a_resize() {
    // A resize rebuilds the media context from the host's appearance, so the flag must live there
    // too: a hook that said `true` and a stylesheet that then said `false` would disagree.
    Window window;
    window.host->set_reduced_motion(true);
    window.host->resize(700.0f, 240.0f, 1.0f);
    if (!expect(window.host->media_context().prefers_reduced_motion && css_says_reduced(window),
                "a resize keeps the reduced-motion answer")) {
        return 5;
    }
    return 0;
}

int the_os_appearance_reaches_the_hook() {
    Window window;
    Recorder recorder;
    window.host->environment_values().attach(
        EnvironmentConsumer{"reduced_motion", &Recorder::set, &recorder});
    tessera::hal::AppearancePreference appearance;
    appearance.reduced_motion = true;
    window.host->set_appearance(appearance);
    if (!expect(recorder.values == std::vector<std::string>{"true"},
                "an OS appearance change pushes the flag once") ||
        !expect(window.host->reduced_motion() && css_says_reduced(window),
                "the animation clamp and `@media` read the same flag")) {
        return 6;
    }
    // The appearance path sets it again at its end; nothing more is pushed.
    window.host->set_appearance(appearance);
    if (!expect(recorder.values.size() == 1, "the same appearance pushes nothing")) {
        return 7;
    }
    return 0;
}

int an_explicit_config_flag_is_the_startup_answer() {
    tessera::app::HostConfig config;
    config.reduced_motion = true;
    Window window(config);
    if (!expect(window.host->reduced_motion() &&
                    window.host->media_context().prefers_reduced_motion && css_says_reduced(window),
                "HostConfig::reduced_motion is what `@media` and the hook start at")) {
        return 8;
    }
    return 0;
}

int the_set_is_provider_scoped() {
    // A motion push never reaches a size-class consumer.
    Window window;
    Recorder motion;
    Recorder breakpoint;
    window.host->environment_values().attach(
        EnvironmentConsumer{"reduced_motion", &Recorder::set, &motion});
    window.host->environment_values().attach(
        EnvironmentConsumer{"breakpoint", &Recorder::set, &breakpoint});
    window.host->set_reduced_motion(true);
    if (!expect(motion.values.size() == 1 && breakpoint.values.empty(),
                "a motion push reaches only the motion consumer")) {
        return 9;
    }
    return 0;
}

} // namespace

int main() {
    for (const int rc :
         {host_pushes_a_change_once(), the_flag_survives_a_resize(),
          the_os_appearance_reaches_the_hook(), an_explicit_config_flag_is_the_startup_answer(),
          the_set_is_provider_scoped()}) {
        if (rc != 0) {
            return rc;
        }
    }
    tessera::testing::out() << "reduced_motion_host: ok\n";
    return 0;
}
