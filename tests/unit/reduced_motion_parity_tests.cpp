// SPDX-License-Identifier: MIT
//
// `useReducedMotion()` preview parity (docs/specs/jsx-subset-v1.md section 7.1, issue #1316,
// ADR-090 decision 4). The hook returns `MediaContext::prefers_reduced_motion`, the value
// `@media (prefers-reduced-motion: reduce)` resolves against, so for every state of the flag:
//
//  1. the Studio canvas shows the hook's answer in the tree (the page's `tessera_canvas_tick`
//  flag),
//  2. the canvas's own cascade answers the same `@media` rule the same way,
//  3. the CSS media-query evaluator over the canvas's and the host's media context agrees, and
//  4. a flag set before `start()` and one flipped after it end in the same tree, and a
//     re-evaluation keeps it.
//
// Registered in `src/compiler/codegen/CMakeLists.txt` next to `scene_viewport_tests`, which also
// links a real `AppHost`.

#include "scene_canvas_test_support.hpp"
#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/responsive/media_query_match.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace {

using namespace canvas_test;

constexpr std::string_view kMotion = R"tsx(import "./Preview.css";

export function Motion(): Node {
  const reduced = useReducedMotion();
  return (
    <View className="box">
      <Text>{reduced ? "reduced" : "full"}</Text>
    </View>
  );
}
)tsx";

// The stylesheet states the same question the hook answers.
constexpr std::string_view kCss = R"(.box { background-color: blue; }
@media (prefers-reduced-motion: reduce) { .box { background-color: red; } }
)";

cli::CanvasSessionSource motion_source() {
    cli::CanvasSessionSource source = source_for(kMotion, "ui/Motion.tsx");
    source.stylesheet = kCss;
    source.stylesheet_file = "ui/Preview.css";
    return source;
}

// What the previewed tree shows for the hook: the Text's run.
std::string shown(const cli::CanvasSceneSession& session) {
    const ui::Node* text = session.root() != nullptr ? find_kind(*session.root(), "Text") : nullptr;
    if (text == nullptr || !text->paint_data().has_value()) {
        return {};
    }
    return std::string(text->paint_data()->text);
}

std::string css_background(const cli::CanvasSceneSession& session) {
    const ui::Node* box = session.root() != nullptr ? find_class(*session.root(), "box") : nullptr;
    return box != nullptr ? background_of(session, *box) : std::string();
}

bool css_evaluator_says_reduced(const tessera::ui::style::MediaContext& context) {
    tessera::ui::responsive::MediaQueryMatcher reduce;
    (void)reduce.parse("(prefers-reduced-motion: reduce)");
    return reduce.matches(context);
}

void test_the_canvas_follows_the_flag() {
    cli::CanvasSceneSession canvas;
    expect(canvas.start(motion_source()).empty(), "the source starts");
    expect(shown(canvas) == "full", "motion is not reduced at start: " + shown(canvas));
    const std::string normal = css_background(canvas);
    expect(!normal.empty(), "the cascade resolves the box");

    canvas.set_reduced_motion(true);
    expect(canvas.needs_frame(), "a changed flag owes a frame");
    expect(shown(canvas) == "reduced", "the hook says reduced: " + shown(canvas));
    const std::string reduced = css_background(canvas);
    expect(reduced != normal, "the @media rule applied: the hook and the stylesheet agree");

    canvas.set_reduced_motion(false);
    expect(shown(canvas) == "full" && css_background(canvas) == normal,
           "clearing the flag restores both answers");
}

void test_the_flag_survives_a_reevaluation_and_a_resize() {
    cli::CanvasSceneSession canvas;
    canvas.set_reduced_motion(true); // before start(): the page ticks before the first frame
    expect(canvas.start(motion_source()).empty(), "the source starts");
    expect(shown(canvas) == "reduced", "a flag set before start() is what the tree starts at");
    (void)canvas.start(motion_source()); // an edit re-evaluates
    expect(shown(canvas) == "reduced", "a re-evaluation keeps the flag");
    expect(canvas.set_viewport(700.0f, 240.0f, 1.0f), "the viewport change lays out");
    expect(shown(canvas) == "reduced", "a resize keeps the flag");
}

void test_the_canvas_and_the_host_agree() {
    for (const bool reduced : {false, true}) {
        cli::CanvasSceneSession canvas;
        canvas.set_reduced_motion(reduced);
        expect(canvas.start(motion_source()).empty(), "the source starts");

        tessera::ui::Node root(1);
        tessera::runtime::ManualClock clock;
        tessera::runtime::RuntimeLoop loop(clock);
        tessera::app::HostConfig config;
        config.reduced_motion = reduced;
        tessera::app::AppHost host(root, tessera::ui::style::compile_stylesheet("* {}"), loop,
                                   config);

        const bool hook = shown(canvas) == "reduced";
        expect(hook == reduced, "the canvas hook answers the flag");
        expect(css_evaluator_says_reduced(host.media_context()) == reduced,
               "the CSS evaluator over the host's context answers the flag");
        expect(css_evaluator_says_reduced(host.media_context()) == hook,
               "the host's @media answer and the canvas hook agree");
        expect(host.reduced_motion() == hook, "the host's animation clamp reads the same value");
    }
}

} // namespace

int main() {
    test_the_canvas_follows_the_flag();
    test_the_flag_survives_a_reevaluation_and_a_resize();
    test_the_canvas_and_the_host_agree();
    if (failures() != 0) {
        tessera::testing::err() << "reduced_motion_parity: " << failures() << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "reduced_motion_parity: ok\n";
    return 0;
}
