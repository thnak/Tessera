// SPDX-License-Identifier: MIT
//
// Behaviors in the design-time preview (ADR-064 item 7, spike #658; behavior-hooks-v1.md section
// 10).
//
// The spec's section 10 says the preview "must create the same registry `Instance` from the IR
// entry and drive it with the session's normalized input". This test proves exactly that, and it is
// the evidence the ADR asks for ("the preview session drives the same Instance, or the spike states
// why it cannot"):
//
//   * a component that calls `usePressFeedback` produces one behavior in the session, named from
//   the
//     registry, attached to the node its `ref` resolved to;
//   * a pointer press reaches the behavior through the session's own `dispatch()`, so the outputs
//     track the scene -- this is what makes a Button look pressed in Studio;
//   * the outputs are the manifest's three, in manifest order, and they default to false;
//   * a component that calls no behavior hook produces no behavior at all, which is what keeps
//   every
//     existing preview unchanged.
//
// Deterministic: no device, no clock, no filesystem.

#include "tessera/testing/err_stream.hpp"
#include "scene_dynamic_test_support.hpp"
#include "scene_prepare.hpp"
#include "scene_session.hpp"
#include "tessera/ui/key_code.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace ui = tessera::ui;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "scene_behavior: " << message << "\n";
        ++g_failures;
    }
}

cli::ScenePreviewOptions options_for(std::string_view file) {
    cli::ScenePreviewOptions options;
    options.file = file;
    options.salt = "preview";
    options.width = 320.0f;
    options.height = 240.0f;
    options.dpi_scale = 1.0f;
    return options;
}

// A Button that reads `usePressFeedback` and paints its own state, so the outputs are observable
// through the tree the preview builds rather than only through the session's accessor. The hook
// forms are the ones the analyzer accepts: `useRef<Button>(null)` (the ref's element type must be
// the element it is attached to) and an explicit `{}` options object.
inline constexpr std::string_view kPressFeedback = R"(export function Press(): Node {
  const target = useRef<Button>(null);
  const press = usePressFeedback(target, {});
  return (
    <View>
      <Button ref={target} automationId="7">
        {press.pressed ? "Pressed" : "Idle"}
      </Button>
    </View>
  );
}
)";

// The same, painting the hovered output, which a rebuild can show without losing the pointer.
inline constexpr std::string_view kHoverPaint = R"(export function Hover(): Node {
  const target = useRef<Button>(null);
  const press = usePressFeedback(target, {});
  return (
    <View>
      <Button ref={target} automationId="7">
        {press.hovered ? "Over" : "Away"}
      </Button>
    </View>
  );
}
)";

// A component with no behavior hook: the preview must build it exactly as before.
inline constexpr std::string_view kNoBehavior = R"(export function Plain(): Node {
  return (
    <View>
      <Text>Plain</Text>
    </View>
  );
}
)";

// The session for `source`, or nullptr with the reason printed. The `PreparedScene` must outlive
// the session (the session borrows the IR's strings), so the caller owns it.
std::unique_ptr<cli::PreviewSession> session_for(const cli::PreparedScene& scene) {
    if (scene.root == nullptr || !scene.sheet.has_value() || scene.module.components.empty()) {
        tessera::testing::err() << "scene_behavior: prepare produced no usable tree\n";
        ++g_failures;
        return nullptr;
    }
    cli::PreviewSession::Options options;
    options.width = 320.0f;
    options.height = 240.0f;
    options.dpi_scale = 1.0f;
    return std::make_unique<cli::PreviewSession>(scene.module, scene.module.components.back(),
                                                 *scene.sheet, options);
}

// The behavior exists, is named from the registry, and is attached to the ref's node.
void test_behavior_attaches() {
    const cli::PreparedScene scene =
        cli::prepare_scene(kPressFeedback, options_for("ui/Press.tsx"));
    expect(scene.error.empty(), "the press-feedback component prepares: " + scene.error);
    if (!scene.error.empty()) {
        return;
    }
    const auto session = session_for(scene);
    if (!session) {
        return;
    }
    expect(session->built(), "the press-feedback component builds: " + session->build_error());
    expect(session->behavior_count() == 1, "one behavior for one hook call (saw " +
                                               std::to_string(session->behavior_count()) + ")");
    if (session->behavior_count() != 1) {
        return;
    }
    expect(session->behavior_name(0) == "press_feedback",
           "the behavior is named from the registry: " + std::string(session->behavior_name(0)));
    expect(session->behavior_attached(0), "the behavior attached to its ref's node");
    // The manifest's three outputs, in manifest order.
    const std::span<const ui::behavior::OutputValue> outputs = session->behavior_outputs(0);
    expect(outputs.size() == 3,
           "press_feedback reports three outputs (saw " + std::to_string(outputs.size()) + ")");
    if (outputs.size() == 3) {
        expect(!outputs[0].boolean, "pressed defaults to false");
        expect(!outputs[1].boolean, "hovered defaults to false");
        expect(!outputs[2].boolean, "focused defaults to false");
    }
}

// A pointer press reaches the behavior through the session's own dispatch, so the outputs follow
// the scene. This is the claim that makes a Button look pressed in Studio.
void test_press_reaches_the_behavior() {
    const cli::PreparedScene scene =
        cli::prepare_scene(kPressFeedback, options_for("ui/Press.tsx"));
    if (!scene.error.empty()) {
        return;
    }
    const auto session = session_for(scene);
    if (!session || session->behavior_count() != 1) {
        return;
    }
    // The button's box, from the live tree: the press must land inside it. The automation id is the
    // IR's `automationId` (7 in the fixture).
    const ui::Node* target = session->find_by_automation_id(7);
    if (target == nullptr) {
        tessera::testing::err() << "scene_behavior: no node with automation id 7\n";
        ++g_failures;
        return;
    }
    const ui::rhi::Rect bounds = target->world_bounds();
    const float x = bounds.x + bounds.width * 0.5f;
    const float y = bounds.y + bounds.height * 0.5f;

    cli::PreviewInput move;
    move.kind = cli::PreviewInput::Kind::PointerMove;
    move.x = x;
    move.y = y;
    session->dispatch(move);

    cli::PreviewInput down;
    down.kind = cli::PreviewInput::Kind::PointerDown;
    down.x = x;
    down.y = y;
    session->dispatch(down);

    const std::span<const ui::behavior::OutputValue> outputs = session->behavior_outputs(0);
    if (outputs.size() == 3) {
        expect(outputs[0].boolean, "pressed after a pointer down inside the target");
        expect(outputs[1].boolean, "hovered after a pointer move onto the target");
    }

    cli::PreviewInput up;
    up.kind = cli::PreviewInput::Kind::PointerUp;
    up.x = x;
    up.y = y;
    session->dispatch(up);
    const std::span<const ui::behavior::OutputValue> after = session->behavior_outputs(0);
    if (after.size() == 3) {
        expect(!after[0].boolean, "not pressed after the pointer is released");
    }
}

bool painted(const cli::PreviewSession& session, std::string_view text) {
    const auto snapshot = tessera::ui::automation::snapshot_scene(session.root());
    return snapshot && scene_dynamic_test::has_text(scene_dynamic_test::texts(*snapshot), text);
}

// A behavior output read in an expression reaches the tree: the live instance feeds the scope, the
// tree is re-evaluated, and the pointer that produced the output survives the rebuild.
void test_output_reaches_the_tree() {
    const cli::PreparedScene scene = cli::prepare_scene(kHoverPaint, options_for("ui/Hover.tsx"));
    if (!scene.error.empty()) {
        expect(false, "the hover component prepares: " + scene.error);
        return;
    }
    const auto session = session_for(scene);
    if (!session || session->behavior_count() != 1) {
        return;
    }
    expect(painted(*session, "Away"), "the default output paints before any input");
    const ui::Node* target = session->find_by_automation_id(7);
    if (target == nullptr) {
        expect(false, "no node with automation id 7");
        return;
    }
    const ui::rhi::Rect bounds = target->world_bounds();
    cli::PreviewInput move;
    move.kind = cli::PreviewInput::Kind::PointerMove;
    move.x = bounds.x + bounds.width * 0.5f;
    move.y = bounds.y + bounds.height * 0.5f;
    session->dispatch(move);
    expect(painted(*session, "Over"), "a pointer over the target paints the hovered output");
    expect(session->behavior_outputs(0).size() == 3 && session->behavior_outputs(0)[1].boolean,
           "the rebuild kept the hover the output came from");
    move.x = 1000.0f;
    move.y = 1000.0f;
    session->dispatch(move);
    expect(painted(*session, "Away"), "leaving the target paints the default again");
}

// A held press survives the rebuild its own output triggers, so the tree paints it while down.
void test_held_press_paints_in_the_tree() {
    const cli::PreparedScene scene =
        cli::prepare_scene(kPressFeedback, options_for("ui/Press.tsx"));
    if (!scene.error.empty()) {
        expect(false, "the press component prepares: " + scene.error);
        return;
    }
    const auto session = session_for(scene);
    if (!session || session->behavior_count() != 1) {
        return;
    }
    const ui::Node* target = session->find_by_automation_id(7);
    if (target == nullptr) {
        expect(false, "no node with automation id 7");
        return;
    }
    const ui::rhi::Rect bounds = target->world_bounds();
    cli::PreviewInput down;
    down.kind = cli::PreviewInput::Kind::PointerDown;
    down.x = bounds.x + bounds.width * 0.5f;
    down.y = bounds.y + bounds.height * 0.5f;
    session->dispatch(down);
    expect(painted(*session, "Pressed"), "the tree paints press.pressed while the pointer is down");
    expect(session->router().active() != nullptr, "the rebuild kept the press active");
    cli::PreviewInput up = down;
    up.kind = cli::PreviewInput::Kind::PointerUp;
    session->dispatch(up);
    expect(painted(*session, "Idle"), "releasing the pointer paints the default again");
    expect(session->router().active() == nullptr, "no press is left active after the release");
}

// A component with no behavior hook produces no behavior, which is what keeps every existing
// preview unchanged.
void test_no_behavior_means_no_instance() {
    const cli::PreparedScene scene = cli::prepare_scene(kNoBehavior, options_for("ui/Plain.tsx"));
    expect(scene.error.empty(), "the plain component prepares: " + scene.error);
    if (!scene.error.empty()) {
        return;
    }
    const auto session = session_for(scene);
    if (!session) {
        return;
    }
    expect(session->built(), "the plain component builds: " + session->build_error());
    expect(session->behavior_count() == 0,
           "a component with no behavior hook has no behavior (saw " +
               std::to_string(session->behavior_count()) + ")");
    expect(session->behavior_outputs(0).empty(), "there is no behavior 0 to read");
    expect(!session->behavior_attached(0), "there is no behavior 0 to be attached");
}

// A hotkeys hook with a callback option (issues #1145, #1161). The TSX writes `onTrigger` as an
// inline arrow, which the lowering turns into a handler; the preview must run it when the chord
// fires, which is what the generated base's `dispatch_behavior_accelerator` does.
inline constexpr std::string_view kHotkeys = R"(export function Keys(): Node {
  const [count, setCount] = useState(0);
  const keys = useHotkeys({ chords: "ctrl+s", onTrigger: () => setCount(count + 1) });
  return (
    <View>
      <Button automationId="7" onClick={() => setCount(count + 1)}>
        {count > 0 ? "Saved" : "Idle"}
      </Button>
    </View>
  );
}
)";

void test_accelerator_runs_the_callback() {
    cli::PreparedScene scene = cli::prepare_scene(kHotkeys, options_for("ui/Keys.tsx"));
    if (!scene.error.empty()) {
        expect(false, "the hotkeys component prepares: " + scene.error);
        return;
    }
    const tessera::compiler::ir::Component& component = scene.module.components.back();
    if (component.behaviors.size() != 1 || component.handlers.empty()) {
        expect(false, "the hotkeys component lowers one behavior and one handler");
        return;
    }
    const auto& args = component.behaviors.front().args;
    if (args.size() != 4 || args.back().name != "onTrigger" || args.back().handler.empty()) {
        expect(false, "the TSX callback option lowers to a handler arg");
        return;
    }
    const auto session = session_for(scene);
    if (!session || session->behavior_count() != 1) {
        return;
    }
    expect(session->behavior_attached(0), "an untargeted hotkeys behavior attaches in the preview");
    expect(painted(*session, "Idle"), "idle before the chord");
    cli::PreviewInput other;
    other.kind = cli::PreviewInput::Kind::KeyDown;
    other.key = 'S';
    other.modifiers = static_cast<std::uint32_t>(ui::Modifier::Shift);
    session->dispatch(other);
    expect(painted(*session, "Idle"), "a chord that is not registered runs nothing");
    cli::PreviewInput chord = other;
    chord.modifiers = static_cast<std::uint32_t>(ui::Modifier::Control);
    session->dispatch(chord);
    expect(painted(*session, "Saved"), "the registered chord runs the callback handler");
}

// The callback payload (#1169): the handler takes the fired chord as a string parameter, and the
// preview binds it from the same `CallbackPayload` the generated base passes to the thunk.
inline constexpr std::string_view kChordLabel = R"(export function Keys(): Node {
  const [last, setLast] = useState("none");
  const keys = useHotkeys({ chords: "ctrl+s,escape", onTrigger: (chord) => setLast(chord) });
  return (
    <View>
      <Button automationId="7" onClick={() => setLast("clicked")}>
        {last}
      </Button>
    </View>
  );
}
)";

void test_callback_payload_binds_the_parameter() {
    cli::PreparedScene scene = cli::prepare_scene(kChordLabel, options_for("ui/Keys.tsx"));
    if (!scene.error.empty()) {
        expect(false, "the chord component prepares: " + scene.error);
        return;
    }
    const tessera::compiler::ir::Component& component = scene.module.components.back();
    if (component.behaviors.size() != 1 || component.handlers.empty() ||
        component.handlers.front().actions.empty()) {
        expect(false, "the chord component lowers one behavior and one handler with an action");
        return;
    }
    // TSX -> IR: the arrow's parameter is typed from the manifest payload (#1161, #1178).
    const tessera::compiler::ir::Handler& handler = component.handlers.front();
    expect(handler.params.size() == 1 && handler.params.front().name == "chord" &&
               handler.params.front().type == "string",
           "the arrow lowers to a handler with one string parameter named chord");
    const auto session = session_for(scene);
    if (!session || session->behavior_count() != 1) {
        return;
    }
    expect(painted(*session, "none"), "the label starts at its initial value");
    cli::PreviewInput save;
    save.kind = cli::PreviewInput::Kind::KeyDown;
    save.key = 'S';
    save.modifiers = static_cast<std::uint32_t>(ui::Modifier::Control);
    session->dispatch(save);
    expect(painted(*session, "ctrl+s"), "the handler read the chord that fired as its parameter");
    expect(session->last_unrun().empty(), "the payload handler ran rather than being reported");
    cli::PreviewInput escape;
    escape.kind = cli::PreviewInput::Kind::KeyDown;
    escape.key = ui::key::kEscape;
    session->dispatch(escape);
    expect(painted(*session, "escape"), "a second chord reports its own spelling");
}

// The KeyEvent payload (#1188): the arrow takes the record as its second parameter and reads a
// field.
inline constexpr std::string_view kChordEvent = R"(export function Keys(): Node {
  const [last, setLast] = useState("none");
  const keys = useHotkeys({ chords: "ctrl+s,escape", onTrigger: (chord, e) => e.key === "s" && setLast("key-s") });
  return (
    <View>
      <Text automationId="7">{last}</Text>
    </View>
  );
}
)";

void test_callback_payload_binds_the_key_event() {
    cli::PreparedScene scene = cli::prepare_scene(kChordEvent, options_for("ui/Keys.tsx"));
    if (!scene.error.empty()) {
        expect(false, "the key event component prepares: " + scene.error);
        return;
    }
    const auto session = session_for(scene);
    if (!session) {
        return;
    }
    cli::PreviewInput save;
    save.kind = cli::PreviewInput::Kind::KeyDown;
    save.key = 'S';
    save.modifiers = static_cast<std::uint32_t>(ui::Modifier::Control);
    session->dispatch(save);
    expect(painted(*session, "key-s"), "the handler read the KeyEvent's key as the W3C name");
    expect(session->last_unrun().empty(), "the record handler ran rather than being reported");
    cli::PreviewInput escape;
    escape.kind = cli::PreviewInput::Kind::KeyDown;
    escape.key = ui::key::kEscape;
    session->dispatch(escape);
    expect(painted(*session, "key-s"), "another key does not match the handler's key test");
}

} // namespace

int main() {
    test_callback_payload_binds_the_key_event();
    test_callback_payload_binds_the_parameter();
    test_accelerator_runs_the_callback();
    test_behavior_attaches();
    test_press_reaches_the_behavior();
    test_held_press_paints_in_the_tree();
    test_no_behavior_means_no_instance();
    test_output_reaches_the_tree();
    if (g_failures != 0) {
        tessera::testing::err() << "scene_behavior: " << g_failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "scene_behavior: ok\n";
    return 0;
}
