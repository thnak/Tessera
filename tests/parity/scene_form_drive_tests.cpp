// SPDX-License-Identifier: MIT
//
// The component-driven half of a form in the preview session (issue #1532): what the lowered
// `setValue`, `trigger`, `reset(values)` and checkbox bindings drive. The harness helpers mirror
// scene_form_session_tests.cpp's.

#include "scene_evaluate.hpp"
#include "scene_preview.hpp"
#include "scene_session.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/state_snapshot.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace ui = tessera::ui;

int failures = 0;

bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "scene_form_drive: " << message << "\n";
        ++failures;
    }
    return condition;
}

ui::style::CompiledStyleSheet preview_sheet() {
    return ui::style::compile_stylesheet("View { display: flex; flex-direction: column; }\n"
                                         "Text { display: block; height: 24px; font-size: 16px; }\n"
                                         "Button { width: 120px; height: 32px; }\n");
}

const cli::ScenePreviewOptions& options() {
    static const cli::ScenePreviewOptions value = [] {
        cli::ScenePreviewOptions made;
        made.file = "ui/Preview.tsx";
        made.salt = "preview";
        return made;
    }();
    return value;
}

std::string text_cell(const ui::StateSnapshot& state, std::string_view name) {
    for (const ui::StateCell& cell : state) {
        if (cell.name != name) {
            continue;
        }
        if (const std::string* value = std::get_if<std::string>(&cell.value)) {
            return *value;
        }
        return "(not a string)";
    }
    return "(missing)";
}

const ui::Node* find_nth(const ui::Node& node, std::string_view kind, int& skip) {
    if (node.element_kind() == kind && skip-- == 0) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const ui::Node* found = find_nth(*child, kind, skip)) {
            return found;
        }
    }
    return nullptr;
}

std::string painted(const cli::PreviewSession& session, std::string_view kind, int index) {
    const ui::Node* node = find_nth(session.root(), kind, index);
    return node != nullptr && node->paint_data() ? node->paint_data()->text : "(none)";
}

bool paints_anywhere(const ui::Node& node, std::string_view text) {
    if (node.paint_data() && node.paint_data()->text.find(text) != std::string::npos) {
        return true;
    }
    for (const auto& child : node.children()) {
        if (paints_anywhere(*child, text)) {
            return true;
        }
    }
    return false;
}

std::uint64_t button_labelled(const ui::Node& root, std::string_view label) {
    int skip = 0;
    while (true) {
        int index = skip++;
        const ui::Node* button = find_nth(root, "Button", index);
        if (button == nullptr) {
            return 0;
        }
        if (paints_anywhere(*button, label)) {
            return button->automation_id();
        }
    }
}

// #1532: what the lowered `setValue`, `trigger` and `reset(values)` drive -- `formValue`,
// `triggerKey` and `resetValues` with `resetKey` -- runs in the preview as in the generated
// binding.
void test_component_state_drives_the_form() {
    constexpr const char* kSource = R"(
import { Form, Field } from "tessera-ui";
export function Edit(): Node {
  const [nick, setNick] = useState<string>("");
  const [check, setCheck] = useState<int>(0);
  const [load, setLoad] = useState<int>(0);
  const [seen, setSeen] = useState<string>("-");
  const [dirty, setDirty] = useState<string>("0");
  return (
    <View>
      <Form initial={["nick="]} resetKey={load} resetValues={["nick=cleo"]}
            onDirty={(e) => setDirty(e.value)}>
        <Field name="nick" label="Nick" required formValue={nick} triggerKey={check}
               onValidate={(e) => setSeen(e.value)}><TextInput /></Field>
      </Form>
      <Button label="Check" onClick={() => setCheck(check + 1)} />
      <Button label="Fill" onClick={() => setNick("bob")} />
      <Button label="Load" onClick={() => setLoad(load + 1)} />
      <Text>{seen}</Text>
      <Text>{dirty}</Text>
    </View>
  );
}
)";
    auto evaluated = cli::evaluate_source(kSource, options().file, options().salt, "Edit");
    if (!expect(evaluated.has_value(),
                "the driven form evaluates: " +
                    (evaluated ? std::string() : evaluated.error().detail))) {
        return;
    }
    const ui::style::CompiledStyleSheet sheet = preview_sheet();
    cli::PreviewSession::Options session_options;
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, session_options);
    if (!expect(session.built(), "the driven form builds: " + session.build_error())) {
        return;
    }
    const auto click = [&](std::string_view label) {
        const std::uint64_t id = button_labelled(session.root(), label);
        return expect(id != 0 && session.click(id).dispatched,
                      "the " + std::string(label) + " button clicks");
    };
    expect(!paints_anywhere(session.root(), "Required"), "an untouched field shows no error");
    if (!click("Check")) {
        return;
    }
    expect(paints_anywhere(session.root(), "Required"), "triggerKey shows the field error");
    click("Fill");
    expect(painted(session, "TextInput", 0) == "bob",
           "formValue reaches the widget, got " + painted(session, "TextInput", 0));
    expect(text_cell(session.state(), "state::seen") == "bob",
           "onValidate reports the set value, got " + text_cell(session.state(), "state::seen"));
    expect(text_cell(session.state(), "state::dirty") == "1", "the form turns dirty");
    click("Load");
    expect(painted(session, "TextInput", 0) == "cleo",
           "reset(values) seeds the widget, got " + painted(session, "TextInput", 0));
    expect(text_cell(session.state(), "state::dirty") == "0", "a reset is pristine");
}

} // namespace

int main() {
    test_component_state_drives_the_form();
    if (failures != 0) {
        tessera::testing::err() << "scene_form_drive: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "scene_form_drive: ok\n";
    return 0;
}
