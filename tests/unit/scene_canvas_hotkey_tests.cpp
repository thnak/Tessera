// SPDX-License-Identifier: MIT
//
// The behavior callback route in the canvas session, the object the Wasm canvas exports drive
// (#1178, #1161): a keyboard chord the page sends through `key()` reaches `useHotkeys`, the
// behavior reports the fired binding, and the arrow `onTrigger: (chord) => ...` runs with the
// chord as its payload. A passing run is the engine's router, the registry behavior and the IR
// handler, with the chord string read from the behavior's own `CallbackPayload`.

#include "scene_canvas_test_support.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/paint_data.hpp"

namespace {

using namespace canvas_test;
namespace key = tessera::ui::key;
using Kind = cli::PreviewInput::Kind;

constexpr std::string_view kHotkeys = R"(export function Keys(): Node {
  const [last, setLast] = useState<string>("none");
  const keys = useHotkeys({ chords: "ctrl+s,escape", onTrigger: (chord) => setLast(chord) });
  return (
    <View>
      <Text>{last}</Text>
    </View>
  );
}
)";

std::string state_text(const cli::CanvasSceneSession& session) {
    for (const ui::StateCell& cell : session.state()) {
        if (cell.name != "state::last") {
            continue;
        }
        if (const std::string* value = std::get_if<std::string>(&cell.value)) {
            return *value;
        }
    }
    return "<missing>";
}

std::uint32_t control() {
    return static_cast<std::uint32_t>(ui::Modifier::Control);
}

void test_chord_reaches_the_arrow_with_its_payload() {
    cli::CanvasSceneSession session;
    if (!session.start(source_for(kHotkeys, "ui/Keys.tsx")).empty()) {
        expect(false, "the hotkeys source starts");
        return;
    }
    expect(state_text(session) == "none", "the state starts at its initial value");

    const cli::CanvasPointerResult plain = session.key(Kind::KeyDown, 'S', 0, false);
    expect(!plain.dispatched || state_text(session) == "none",
           "a key that is not a registered chord runs nothing");
    expect(state_text(session) == "none", "an unregistered chord leaves the state alone");

    const cli::CanvasPointerResult save = session.key(Kind::KeyDown, 'S', control(), false);
    expect(state_text(session) == "ctrl+s",
           "the arrow received the chord that fired: " + state_text(session));
    expect(!save.ran.empty(), "the callback handler is reported as run");
    expect(save.unrun.empty(), "nothing is reported as not run");
    expect(save.handled, "the page is told the chord was consumed (it prevents the browser's)");
    expect(save.changed, "the state change owes a frame");
    const ui::Node* label = find_kind(*session.root(), "Text");
    const auto paint = label != nullptr ? label->paint_data() : std::nullopt;
    expect(paint.has_value() && paint->text == "ctrl+s", "the label shows the chord after rebuild");

    (void)session.key(Kind::KeyUp, 'S', control(), false);
    const cli::CanvasPointerResult escape = session.key(Kind::KeyDown, key::kEscape, 0, false);
    expect(state_text(session) == "escape", "a second chord reports its own spelling");
    expect(escape.handled, "the second chord is consumed too");
}

} // namespace

int main() {
    test_chord_reaches_the_arrow_with_its_payload();
    if (failures() != 0) {
        tessera::testing::err() << "scene_canvas_hotkey: " << failures() << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "scene_canvas_hotkey: ok\n";
    return 0;
}
