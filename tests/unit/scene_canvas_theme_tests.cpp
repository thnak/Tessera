// SPDX-License-Identifier: MIT
//
// The canvas preview applies the project's theme asset (issue #1182, compiler-wasm.md
// section 10.2).
//
// Until #1182 the session held the asset's bytes only to measure a `token` commit's offsets in, so
// a rule reading `var(--accent)` resolved to nothing in the preview while a native build resolved
// it from the theme. The hand-over now also enters the cascade as `Origin::Theme`, and a re-staging
// restyles the RUNNING tree in place. Each clause is asserted through the engine's own cascade
// (`SceneStyleTree::compute` over the session's sheet), never a constant:
//
//  1. The staged theme's token resolves in the author's rule, and a frame is owed.
//  2. An identical re-staging is a no-op: no restyle, no frame (the page calls it on every apply).
//  3. A token edit re-resolves in place: the new value shows, the cascade generation moves by one.
//  4. The active theme id picks the theme; an unknown id falls back to the asset's `start`.
//  5. Text that does not parse is refused with a message and keeps the last good theme.
//  6. A re-evaluation (a source edit) keeps the theme; a theme staged before the first evaluation
//     is picked up by it.
//  7. Empty text clears the theme.
//  8. The report the page parses.
//  9. The one-shot scene (`prepare_scene`, the scene snapshot module and the native CLI) applies
//  the
//     same asset from `ScenePreviewOptions` / `ProjectInput` (issue #1193), so a computed style
//     there resolves `var(--token)` as the canvas does.

#include "scene_canvas_test_support.hpp"
#include "scene_canvas_theme.hpp"
#include "scene_prepare.hpp"

#include <array>
#include <string>
#include <string_view>

namespace {

using namespace canvas_test;

constexpr std::string_view kCard = R"tsx(import "./Preview.css";

export function Card(): Node {
  return (
    <View className="card">
      <Text>Hello</Text>
    </View>
  );
}
)tsx";

// The same component with one more child, so the source differs and `start()` re-evaluates.
constexpr std::string_view kCardEdited = R"tsx(import "./Preview.css";

export function Card(): Node {
  return (
    <View className="card">
      <Text>Hello</Text>
      <Text>World</Text>
    </View>
  );
}
)tsx";

constexpr std::string_view kCss =
    ".card { background-color: var(--accent); width: 100px; height: 40px; }\n";

std::string asset(std::string_view light, std::string_view dark) {
    std::string text = R"({"schemaVersion":1,"start":"light","themes":{"light":{"--accent":")";
    text += light;
    text += R"("},"dark":{"--accent":")";
    text += dark;
    text += R"("}}})";
    return text;
}

cli::CanvasSessionSource card_source(std::string_view text = kCard) {
    cli::CanvasSessionSource source = source_for(text, "ui/Card.tsx");
    source.stylesheet = kCss;
    source.stylesheet_file = "ui/Preview.css";
    return source;
}

std::string card_background(const cli::CanvasSceneSession& session) {
    const ui::Node* card = find_class(*session.root(), "card");
    return card != nullptr ? background_of(session, *card) : std::string("<no card>");
}

constexpr std::string_view kFile = "assets/app.theme.json";

void test_staged_theme_resolves_and_owes_a_frame() {
    cli::CanvasSceneSession session;
    CanvasHarness harness;
    expect(harness.ready(), "the null device builds");
    expect(session.start(card_source()).empty(), "the card starts");
    const std::string before = card_background(session);
    expect(harness.draw(session), "the first frame is owed");
    expect(!harness.draw(session), "an idle scene paints nothing");

    const cli::ThemeStageResult staged =
        session.set_theme_asset(std::string(kFile), asset("#ff0000", "#0000ff"), "light");
    expect(staged.accepted && staged.error.empty(), "the asset is accepted");
    expect(staged.changed, "a running tree was restyled");
    const std::string red = card_background(session);
    expect(!red.empty() && red != before, "var(--accent) now resolves, got `" + red + "`");
    expect(harness.draw(session), "a theme change owes exactly one frame");
    expect(!harness.draw(session), "and then the scene is idle again");

    // 2. Identical re-staging.
    const std::uint64_t generation = session.cascade_generation();
    const cli::ThemeStageResult again =
        session.set_theme_asset(std::string(kFile), asset("#ff0000", "#0000ff"), "light");
    expect(again.accepted && !again.changed, "an identical staging changes nothing");
    expect(session.cascade_generation() == generation, "and does not re-resolve the cascade");
    expect(!harness.draw(session), "and owes no frame");
    // A change only in the INACTIVE theme changes no pixel either.
    const cli::ThemeStageResult inactive =
        session.set_theme_asset(std::string(kFile), asset("#ff0000", "#00ff00"), "light");
    expect(inactive.accepted && !inactive.changed, "an edit of the inactive theme is a no-op");

    // 3. A token edit.
    const cli::ThemeStageResult edited =
        session.set_theme_asset(std::string(kFile), asset("#0000ff", "#00ff00"), "light");
    expect(edited.changed, "a token edit restyles");
    const std::string blue = card_background(session);
    expect(blue != red && !blue.empty(), "the new value shows, got `" + blue + "`");
    expect(session.cascade_generation() == generation + 1, "one re-resolve per edit");
    expect(harness.draw(session), "and one frame");

    // 4. The active theme id.
    expect(session.set_theme_asset(std::string(kFile), asset("#0000ff", "#00ff00"), "dark").changed,
           "switching the active theme restyles");
    const std::string green = card_background(session);
    expect(green != blue && !green.empty(), "the dark theme's token shows, got `" + green + "`");
    expect(session.set_theme_asset(std::string(kFile), asset("#0000ff", "#00ff00"), "nope").changed,
           "an unknown id falls back to start");
    expect(card_background(session) == blue, "start (light) is back");

    // 5. Unparsable text.
    const cli::ThemeStageResult broken =
        session.set_theme_asset(std::string(kFile), "{\"themes\": {\"light\": {\"--acc", "light");
    expect(!broken.accepted && !broken.changed && !broken.error.empty(),
           "half-typed text is refused with a message");
    expect(card_background(session) == blue, "and the last good theme stays in force");

    // 6. A re-evaluation keeps the theme.
    expect(session.start(card_source(kCardEdited)).empty(), "an edited source evaluates");
    expect(card_background(session) == blue, "the theme survives a re-evaluation");

    // 7. Empty text clears it.
    const cli::ThemeStageResult cleared = session.set_theme_asset("", "", "");
    expect(cleared.accepted && cleared.changed, "an empty hand-over clears the theme");
    expect(card_background(session) == before, "and the token resolves to nothing again");
}

void test_theme_staged_before_the_first_evaluation() {
    cli::CanvasSceneSession session;
    const cli::ThemeStageResult staged =
        session.set_theme_asset(std::string(kFile), asset("#ff0000", "#0000ff"), "light");
    expect(staged.accepted && !staged.changed, "with no tree there is nothing to restyle");
    expect(session.start(card_source()).empty(), "the card starts");
    const std::string red = card_background(session);
    expect(!red.empty() && red != "<no card>", "the first evaluation already has the theme");
}

std::string prepared_background(const cli::PreparedScene& scene) {
    const ui::Node* card = scene.root ? find_class(*scene.root, "card") : nullptr;
    if (card == nullptr || !scene.sheet.has_value()) {
        return "<no card>";
    }
    ui::style::SceneStyleTree tree(*scene.root);
    const ui::style::ComputedStyle style = tree.compute(*scene.sheet, *card);
    const auto value = style.find("background-color");
    return value != nullptr ? std::string(*value) : std::string();
}

void test_one_shot_scene_applies_the_theme() {
    cli::ScenePreviewOptions options;
    options.file = "ui/Card.tsx";
    options.stylesheet = kCss;
    options.stylesheet_file = "ui/Preview.css";
    const cli::PreparedScene none = cli::prepare_scene(kCard, options);
    expect(none.error.empty(), "the card prepares without a theme: " + none.error);
    const std::string unthemed = prepared_background(none);

    const std::string red = asset("#ff0000", "#0000ff");
    options.theme_asset = red;
    options.theme_id = "light";
    const std::string light = prepared_background(cli::prepare_scene(kCard, options));
    expect(!light.empty() && light != unthemed && light != "<no card>",
           "var(--accent) resolves from the theme, got `" + light + "`");

    // The active theme id picks the theme, and an unknown id falls back to the asset's start.
    options.theme_id = "dark";
    const std::string dark = prepared_background(cli::prepare_scene(kCard, options));
    expect(!dark.empty() && dark != light, "the dark theme resolves to another colour");
    options.theme_id = "missing";
    expect(prepared_background(cli::prepare_scene(kCard, options)) == light,
           "an unknown id falls back to the start theme");

    // Text that does not parse is ignored: the scene is the unthemed one, not a failure.
    options.theme_asset = "{ not json";
    const cli::PreparedScene refused = cli::prepare_scene(kCard, options);
    expect(refused.error.empty() && prepared_background(refused) == unthemed,
           "a refused asset leaves the scene unthemed");

    // The same asset through the whole-project overload (what the Wasm stage hands over).
    const std::array<cli::ProjectFile, 1> sources{{{"ui/Card.tsx", kCard}}};
    const std::array<cli::ProjectFile, 1> sheets{{{"ui/Preview.css", kCss}}};
    cli::ProjectInput project{sources, sheets, "ui/Card.tsx"};
    project.theme_asset = red;
    project.theme_id = "light";
    expect(prepared_background(cli::prepare_scene(project, cli::ScenePreviewOptions{})) == light,
           "the project overload agrees with the single-file one");
}

void test_report() {
    cli::ThemeStageResult result;
    result.changed = true;
    expect(
        cli::theme_stage_report_json(result, true) ==
            "{\"themeVersion\":1,\"ok\":true,\"accepted\":true,\"changed\":true,\"error\":\"\"}\n",
        "the report is one line with the fields the page reads");
    result.accepted = false;
    result.changed = false;
    result.error = "a \"quoted\" line\nbreak";
    expect(cli::theme_stage_report_json(result, true)
                   .find("\"error\":\"a \\\"quoted\\\" line\\nbreak\"") != std::string::npos,
           "the message is escaped");
    expect(cli::theme_stage_report_json({}, false).find("\"ok\":false") != std::string::npos,
           "no session answers ok:false");
}

} // namespace

int main() {
    test_staged_theme_resolves_and_owes_a_frame();
    test_theme_staged_before_the_first_evaluation();
    test_one_shot_scene_applies_the_theme();
    test_report();
    return failures() == 0 ? 0 : 1;
}
