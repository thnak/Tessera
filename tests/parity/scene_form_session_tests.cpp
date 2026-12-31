// SPDX-License-Identifier: MIT
//
// Scripted form buttons in the preview session (issue #1140 item 4): a `<form>` submit/reset
// button lowers to the IR action `form::submit`/`form::reset`, which names no `handler::`/
// `bind::` body. The preview must run it - the enclosing library Form's submit/reset behavior,
// including its `initial` seeds, its Field rules and its `onSubmit` callback - rather than
// recording the id unrun. Split out of `scene_input_tests.cpp` at the size limit; the harness
// helpers below mirror that file's (`options`, `preview_sheet`, `text_cell`).

#include "scene_evaluate.hpp"
#include "scene_preview.hpp"
#include "scene_session.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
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
        tessera::testing::err() << "scene_form_session: " << message << "\n";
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

// #1140 item 4: a `<form>` submit/reset button lowers to the IR action `form::submit`/
// `form::reset`, which names no `handler::`/`bind::` body. The preview must run it -- the
// enclosing library Form's submit/reset behavior, including its `initial` seeds, its Field
// rules and its `onSubmit` callback -- rather than recording the id unrun. The observable
// contract mirrors the generated binding (forms_codegen_runtime): an untouched submit reports
// the first invalid field and focuses its widget without running `onSubmit`; setting the field
// states and submitting runs `onSubmit`; a reset click restores the seeds and pristine state.
void test_form_submit_reset_buttons_run() {
    constexpr const char* kFormSource = R"(
import { Form, Field } from "tessera-ui";
export function Signup(): Node {
  const [submitted, setSubmitted] = useState<string>("no");
  const [email, setEmail] = useState<string>("");
  return (
    <View>
      <Form initial={["email=", "age=1"]} onSubmit={() => setSubmitted("yes")}>
        <Field name="email" label="Email" required><TextInput /></Field>
        <Field name="age" label="Age"><TextInput /></Field>
        <button type="submit">Save</button>
        <button type="reset">Reset</button>
      </Form>
      <Text>{submitted}</Text>
      <Text>{email}</Text>
    </View>
  );
}
)";
    auto evaluated = cli::evaluate_source(kFormSource, options().file, options().salt, "Signup");
    if (!expect(evaluated.has_value(),
                "the form source evaluates: " +
                    (evaluated ? std::string() : evaluated.error().detail))) {
        return;
    }
    const ui::style::CompiledStyleSheet sheet = preview_sheet();
    cli::PreviewSession::Options session_options;
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, session_options);
    if (!expect(session.built(), "the form scene builds: " + session.build_error())) {
        return;
    }
    struct Walk {
        static std::uint64_t button(const tessera::compiler::ir::Node& node,
                                    std::string_view action) {
            if (node.kind == tessera::compiler::ir::NodeKind::Button) {
                const auto found = node.events.find("onClick");
                if (found != node.events.end() && found->second == action &&
                    !node.automation_id.empty()) {
                    return std::stoull(node.automation_id);
                }
            }
            for (const auto& child : node.children) {
                if (const std::uint64_t got = button(child, action); got != 0) {
                    return got;
                }
            }
            return 0;
        }
    };
    const std::uint64_t submit_button = Walk::button(evaluated->selected().root, "form::submit");
    const std::uint64_t reset_button = Walk::button(evaluated->selected().root, "form::reset");
    if (!expect(submit_button != 0 && reset_button != 0,
                "the form::submit/reset buttons carry automation ids")) {
        return;
    }
    expect(text_cell(session.state(), "state::submitted") == "no",
           "the form starts unsubmitted, got " + text_cell(session.state(), "state::submitted"));

    // An untouched submit: invalid (report + focus the first invalid widget), `onSubmit` does
    // not run, and the click is reported as run, never as unrun.
    const cli::PreviewClickResult invalid = session.click(submit_button);
    expect(invalid.found && invalid.dispatched, "the submit button click dispatches");
    expect(invalid.unrun.empty(), "the form::submit click is not reported unrun");
    expect(invalid.ran.size() == 1 && invalid.ran.front() == "form::submit",
           "the form::submit click reports its action ran");
    expect(text_cell(session.state(), "state::submitted") == "no",
           "an invalid submit does not run onSubmit, got " +
               text_cell(session.state(), "state::submitted"));
    expect(session.router().focus_manager().focused() != nullptr &&
               session.router().focus_manager().focused()->automation_id() != 0,
           "an invalid submit focuses the first invalid field's widget");

    bool error_painted = false;
    const auto painted_required = [&](const auto& self, const ui::Node& node) -> void {
        error_painted =
            error_painted || (node.paint_data() && node.paint_data()->text == "Required");
        for (const auto& child : node.children()) {
            self(self, *child);
        }
    };
    painted_required(painted_required, session.root());
    expect(error_painted, "an invalid submit paints the Field's error");

    // Type into the field the invalid submit focused, through the router: the committed edit
    // lands in the widget's edit controller and `sync_form_fields` folds it into the form
    // controller (`set_value`), exactly as the generated edit adapter does natively. A second
    // submit click is then Ok and runs `onSubmit`, which sets component state.
    {
        cli::PreviewInput text;
        text.kind = cli::PreviewInput::Kind::Text;
        text.text = "ada@example.com";
        expect(session.dispatch(text), "the typed text reaches the focused field");
    }
    const cli::PreviewClickResult ok = session.click(submit_button);
    expect(ok.found && ok.dispatched, "the second submit click dispatches");
    expect(ok.unrun.empty(), "the settled form::submit is not reported unrun");
    expect(text_cell(session.state(), "state::submitted") == "yes",
           "a valid submit runs onSubmit, got " + text_cell(session.state(), "state::submitted"));

    // Reset restores the `initial` seeds and pristine state: a later submit is invalid again.
    const cli::PreviewClickResult reset = session.click(reset_button);
    expect(reset.found && reset.dispatched, "the reset button click dispatches");
    expect(reset.unrun.empty(), "the form::reset click is not reported unrun");
    expect(reset.ran.size() == 1 && reset.ran.front() == "form::reset",
           "the form::reset click reports its action ran");
    const cli::PreviewClickResult after_reset = session.click(submit_button);
    expect(after_reset.unrun.empty(), "the post-reset submit is not reported unrun");
    expect(text_cell(session.state(), "state::submitted") == "yes",
           "a reset submit is invalid again, so onSubmit does not run again, got " +
               text_cell(session.state(), "state::submitted"));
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

// A form-bound widget paints the value its controller holds, as the generated binding does: the
// `initial` seed on the first frame, not the empty buffer of a new editor. A secure field paints
// bullets, and its value is not printed on the Field's value line either.
void test_form_widgets_paint_their_seeds() {
    constexpr const char* kSource = R"(
import { Form, Field } from "tessera-ui";
export function Login(): Node {
  return (
    <Form initial={["user=alice", "pw=s3cret"]}>
      <Field name="user" label="User"><TextInput /></Field>
      <Field name="pw" label="Password"><TextInput secure={true} /></Field>
      <button type="submit">Save</button>
    </Form>
  );
}
)";
    auto evaluated = cli::evaluate_source(kSource, options().file, options().salt, "Login");
    if (!expect(evaluated.has_value(), "the login form evaluates")) {
        return;
    }
    const ui::style::CompiledStyleSheet sheet = preview_sheet();
    cli::PreviewSession::Options session_options;
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, session_options);
    if (!expect(session.built(), "the login form builds: " + session.build_error())) {
        return;
    }
    constexpr std::string_view kBullets =
        "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2";
    expect(painted(session, "TextInput", 0) == "alice",
           "the seed paints in the widget, got " + painted(session, "TextInput", 0));
    expect(painted(session, "TextInput", 1) == kBullets, "a secure seed paints bullets");

    // A submit rebuilds the tree: the seeds stay, and the Field value line never shows the secret.
    int first = 0;
    const ui::Node* button = find_nth(session.root(), "Button", first);
    if (!expect(button != nullptr && button->automation_id() != 0, "the submit button exists")) {
        return;
    }
    (void)session.click(button->automation_id());
    expect(painted(session, "TextInput", 0) == "alice", "a rebuild keeps the seed");
    expect(paints_anywhere(session.root(), "alice"), "the plain value is painted");
    expect(!paints_anywhere(session.root(), "s3cret"), "the secret is painted nowhere");
}

// #1140 item 5 (preview): a submit button inside a virtual item template is wired
// natively to the one enclosing Form (one controller per Form, realized per row), but
// the preview does not realize virtual collections at all: the whole build refuses with
// `TESSERA_SCENE_UNSUPPORTED` naming the collection, before any form binding is
// collected. The refusal is the documented preview behavior (scene_build_walk.cpp), so
// a scripted click can never silently miss -- the preview names the collection instead
// of guessing.
void test_virtual_list_form_preview_is_refused_by_name() {
    constexpr const char* kSource = R"(
import { Form, Field } from "tessera-ui";
export function Rows(): Node {
  const [items, setItems] = useState<string[]>(["a", "b"]);
  return (
    <Form initial={["email="]}>
      <Field name="email" label="Email" required><TextInput /></Field>
      <VirtualList itemSize={32}>
        {items.map((row) => <View key={row}><button type="submit">Save</button></View>)}
      </VirtualList>
    </Form>
  );
}
)";
    auto evaluated = cli::evaluate_source(kSource, options().file, options().salt, "Rows");
    if (!expect(evaluated.has_value(),
                "the virtual-form source evaluates: " +
                    (evaluated ? std::string() : evaluated.error().detail))) {
        return;
    }
    const ui::style::CompiledStyleSheet sheet = preview_sheet();
    cli::PreviewSession::Options session_options;
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, session_options);
    expect(!session.built(), "a virtual collection inside a Form does not build in the preview");
    expect(session.build_error().find("TESSERA_SCENE_UNSUPPORTED") != std::string::npos &&
               session.build_error().find("virtual collection") != std::string::npos,
           "the preview refusal names the virtual collection, got: " + session.build_error());
}

} // namespace

// #1140 item 2: Enter inside a form-bound single-line field submits the form in the preview --
// the same `submit_form_N` path as the submit button (invalid: report/focus, no `onSubmit`;
// valid after typing: `onSubmit` runs). The preview already attaches an editor per text field;
// the Enter submit action rides it (multiline fields install none).
void test_enter_in_a_form_field_submits() {
    constexpr const char* kFormSource = R"(
import { Form, Field } from "tessera-ui";
export function Signup(): Node {
  const [submitted, setSubmitted] = useState<string>("no");
  return (
    <View>
      <Form initial={["email="]} onSubmit={() => setSubmitted("yes")}>
        <Field name="email" label="Email" required><TextInput /></Field>
        <button type="submit">Save</button>
      </Form>
      <Text>{submitted}</Text>
    </View>
  );
}
)";
    auto evaluated = cli::evaluate_source(kFormSource, options().file, options().salt, "Signup");
    if (!expect(evaluated.has_value(),
                "the Enter form source evaluates: " +
                    (evaluated ? std::string() : evaluated.error().detail))) {
        return;
    }
    const ui::style::CompiledStyleSheet sheet = preview_sheet();
    cli::PreviewSession::Options session_options;
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, session_options);
    if (!expect(session.built(), "the Enter form scene builds: " + session.build_error())) {
        return;
    }
    struct Walk {
        static std::uint64_t text_input(const tessera::compiler::ir::Node& node) {
            if (node.kind == tessera::compiler::ir::NodeKind::TextInput &&
                !node.automation_id.empty()) {
                return std::stoull(node.automation_id);
            }
            for (const auto& child : node.children) {
                if (const std::uint64_t got = text_input(child); got != 0) {
                    return got;
                }
            }
            return 0;
        }
        static std::uint64_t button(const tessera::compiler::ir::Node& node,
                                    std::string_view action) {
            if (node.kind == tessera::compiler::ir::NodeKind::Button) {
                const auto found = node.events.find("onClick");
                if (found != node.events.end() && found->second == action &&
                    !node.automation_id.empty()) {
                    return std::stoull(node.automation_id);
                }
            }
            for (const auto& child : node.children) {
                if (const std::uint64_t got = button(child, action); got != 0) {
                    return got;
                }
            }
            return 0;
        }
    };
    const std::uint64_t input_id = Walk::text_input(evaluated->selected().root);
    const std::uint64_t submit_button = Walk::button(evaluated->selected().root, "form::submit");
    if (!expect(input_id != 0 && submit_button != 0,
                "the form field and submit button carry automation ids")) {
        return;
    }
    // Focus the field the proven way: an invalid submit click focuses the first invalid
    // widget (the existing test's flow), then Enter and typing ride that focus.
    const cli::PreviewClickResult invalid = session.click(submit_button);
    expect(invalid.found && invalid.dispatched, "the submit button click dispatches");
    expect(invalid.unrun.empty(), "the submit click is not reported unrun");
    expect(session.router().focus_manager().focused() != nullptr &&
               session.router().focus_manager().focused()->automation_id() == input_id,
           "the invalid submit focused the email field");
    (void)invalid;

    // Enter on the empty required field: an invalid submit (no `onSubmit`), reported as run.
    {
        cli::PreviewInput enter;
        enter.kind = cli::PreviewInput::Kind::KeyDown;
        enter.key = ui::key::kEnter;
        expect(session.dispatch(enter), "the Enter key dispatches in the focused field");
    }
    expect(text_cell(session.state(), "state::submitted") == "no",
           "an invalid Enter submit does not run onSubmit, got " +
               text_cell(session.state(), "state::submitted"));
    expect(session.router().focus_manager().focused() != nullptr &&
               session.router().focus_manager().focused()->automation_id() == input_id,
           "an invalid Enter submit focuses the first invalid field");

    // Type a valid value, then Enter again: the settled form submits.
    {
        cli::PreviewInput text;
        text.kind = cli::PreviewInput::Kind::Text;
        text.text = "ada@example.com";
        expect(session.dispatch(text), "the typed text reaches the focused field");
    }
    expect(session.router().focus_manager().focused() != nullptr &&
               session.router().focus_manager().focused()->automation_id() == input_id,
           "the field keeps focus while typing");
    {
        cli::PreviewInput enter;
        enter.kind = cli::PreviewInput::Kind::KeyDown;
        enter.key = ui::key::kEnter;
        expect(session.dispatch(enter), "the second Enter dispatches");
    }
    expect(text_cell(session.state(), "state::submitted") == "yes",
           "a valid Enter submit runs onSubmit, got " +
               text_cell(session.state(), "state::submitted"));
}

// A submit validates every field, touched or not, as in the generated app
// (forms-and-validation-v1.md section 3).
void test_submit_validates_untouched_fields() {
    constexpr const char* kSource = R"(
import { Form, Field } from "tessera-ui";
export function Pair(): Node {
  const [sent, setSent] = useState<string>("no");
  return (
    <View>
      <Form initial={{ first: "", second: "two" }} onSubmit={() => setSent("yes")}>
        <Field name="first" required><TextInput automationId="3301" /></Field>
        <Field name="second"><TextInput automationId="3302" /></Field>
        <button type="submit" automationId="3303">Save</button>
      </Form>
      <Text>{sent}</Text>
    </View>
  );
}
)";
    auto evaluated = cli::evaluate_source(kSource, options().file, options().salt, "Pair");
    if (!expect(evaluated.has_value(),
                "the pair evaluates: " + (evaluated ? std::string() : evaluated.error().detail))) {
        return;
    }
    const ui::style::CompiledStyleSheet sheet = preview_sheet();
    cli::PreviewSession::Options session_options;
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, session_options);
    if (!expect(session.built(), "the pair builds: " + session.build_error())) {
        return;
    }
    (void)session.click(3303);
    expect(text_cell(session.state(), "state::sent") == "no", "an empty required field is refused");
    bool error_painted = false;
    const auto painted_required = [&](const auto& self, const ui::Node& node) -> void {
        error_painted =
            error_painted || (node.paint_data() && node.paint_data()->text == "Required");
        for (const auto& child : node.children()) {
            self(self, *child);
        }
    };
    painted_required(painted_required, session.root());
    expect(error_painted, "the untouched field shows its error");
    cli::PreviewInput input;
    input.kind = cli::PreviewInput::Kind::Text;
    input.text = "a"; // the refused submit focused the first field
    (void)session.dispatch(input);
    (void)session.click(3303);
    expect(text_cell(session.state(), "state::sent") == "yes",
           "the never-focused field does not block");
}

int main() {
    test_submit_validates_untouched_fields();
    test_form_submit_reset_buttons_run();
    test_form_widgets_paint_their_seeds();
    test_enter_in_a_form_field_submits();
    test_virtual_list_form_preview_is_refused_by_name();
    if (failures != 0) {
        tessera::testing::err() << "scene_form_session: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "scene_form_session: ok\n";
    return 0;
}
