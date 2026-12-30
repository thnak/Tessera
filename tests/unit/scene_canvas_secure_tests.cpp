// SPDX-License-Identifier: MIT
//
// A `secure` TextInput in the canvas session, the object the preview and the dev session drive
// (#1130): it paints one bullet per grapheme, keeps the value in the state, reports itself secure,
// refuses the page's Copy and Cut, and a reveal button flips all of it both ways.

#include "scene_canvas_test_support.hpp"
#include "scene_session.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/automation/scene_snapshot.hpp"
#include "tessera/ui/automation/snapshot_json.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/paint_data.hpp"

namespace {

using namespace canvas_test;
namespace automation = tessera::ui::automation;
namespace key = tessera::ui::key;
using Kind = cli::PreviewInput::Kind;

constexpr std::string_view kForm = R"(export function Login(): Node {
  const [secret, setSecret] = useState<bool>(true);
  const [value, setValue] = useState<string>("hunter2");
  return (
    <View>
      <TextInput secure={secret} value={value} onChange={(e) => setValue(e.value)} />
      <Button onClick={() => setSecret(!secret)}>Reveal</Button>
    </View>
  );
}
)";

std::string painted(const cli::CanvasSceneSession& session) {
    const ui::Node* field = find_kind(*session.root(), "TextInput");
    const auto paint = field != nullptr ? field->paint_data() : std::nullopt;
    return paint.has_value() ? paint->text : std::string("<missing>");
}

std::string bullets(std::size_t count) {
    std::string out;
    for (std::size_t i = 0; i < count; ++i) {
        out += "\xE2\x80\xA2";
    }
    return out;
}

std::string snapshot_json(const cli::CanvasSceneSession& session) {
    const auto snapshot = automation::snapshot_scene(*session.root());
    return snapshot ? automation::snapshot_to_json(*snapshot) : std::string("<failed>");
}

void press(cli::CanvasSceneSession& session, std::uint32_t code) {
    (void)session.key(Kind::KeyDown, code, 0, false);
    (void)session.key(Kind::KeyUp, code, 0, false);
}

void test_secure_field_and_reveal() {
    cli::CanvasSceneSession session;
    if (!session.start(source_for(kForm, "ui/Login.tsx")).empty()) {
        expect(false, "the login source starts");
        return;
    }
    expect(painted(session) == bullets(7), "masked before focus: " + painted(session));
    press(session, key::kTab);
    expect(session.preview()->focused_text_field().secure, "the focused field reports secure");
    (void)session.text(Kind::Text, "x");
    expect(painted(session) == bullets(8), "typed text stays masked: " + painted(session));
    expect(snapshot_json(session).find("hunter2") == std::string::npos,
           "the automation snapshot holds no plaintext");

    (void)session.key(Kind::KeyDown, 'A', static_cast<std::uint32_t>(ui::Modifier::Control), false);
    const cli::CanvasPointerResult copy = session.text_clipboard(false);
    expect(!copy.has_text && copy.text.empty(), "Copy hands the page nothing");
    const cli::CanvasPointerResult cut = session.text_clipboard(true);
    expect(!cut.has_text && painted(session) == bullets(8), "Cut takes and deletes nothing");

    press(session, key::kTab); // to the button
    press(session, key::kEnter);
    expect(painted(session).starts_with("hunter2"), "revealed: " + painted(session));
    press(session, key::kEnter);
    expect(painted(session) == bullets(8), "hidden again: " + painted(session));
}

} // namespace

int main() {
    test_secure_field_and_reveal();
    if (failures() != 0) {
        tessera::testing::err() << "scene_canvas_secure: " << failures() << " failure(s)\n";
        return 1;
    }
    return 0;
}
