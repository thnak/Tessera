// SPDX-License-Identifier: MIT
//
// ADR-165 slice 0 in the preview session: a text field in a per-item component instance keeps its
// text, focus, caret and component state while the rows around it move. The generated-app side of
// the same proof is tests/unit/row_instances.

#include "scene_evaluate.hpp"
#include "scene_preview.hpp"
#include "scene_session.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace ui = tessera::ui;

int failures = 0;

bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "scene_row_instances: " << message << "\n";
        ++failures;
    }
    return condition;
}

constexpr const char* kSource = R"(
function Row({ title }: { title: string }) {
  const [draft, setDraft] = useState<string>(title);
  return (
    <View>
      <Text>{title}</Text>
      <TextInput value={draft} onChange={(e) => setDraft(e.value)} />
    </View>
  );
}

export function Edit(): Node {
  const [items, setItems] = useState<string[]>(["alpha", "beta", "gamma"]);
  return (
    <View>
      <Button automationId="7001" label="drop" onClick={() => setItems(items.slice(1))} />
      <Button automationId="7002" label="rotate"
              onClick={() => setItems([...items.slice(1), ...items.slice(0, 1)])} />
      {items.map((item) => (
        <Row key={item} title={item} />
      ))}
    </View>
  );
}
)";

// The `index`th text field in document order.
const ui::Node* field(const ui::Node& node, int& index) {
    if (node.element_kind() == "TextInput" && index-- == 0) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const ui::Node* found = field(*child, index)) {
            return found;
        }
    }
    return nullptr;
}

const ui::Node* field_at(const cli::PreviewSession& session, int index) {
    return field(session.root(), index);
}

std::string fields(const cli::PreviewSession& session) {
    std::string all;
    for (int i = 0;; ++i) {
        const ui::Node* node = field_at(session, i);
        if (node == nullptr) {
            return all;
        }
        all += node->paint_data() ? std::string(node->paint_data()->text) : std::string("?");
        all += ' ';
    }
}

void send(cli::PreviewSession& session, cli::PreviewInput::Kind kind, std::uint32_t key,
          std::string text = {}) {
    cli::PreviewInput input;
    input.kind = kind;
    input.key = key;
    input.text = std::move(text);
    (void)session.dispatch(input);
}

void focus_field(cli::PreviewSession& session, int index) {
    const ui::Node* node = field_at(session, index);
    if (!expect(node != nullptr, "the field exists")) {
        return;
    }
    const auto bounds = node->world_bounds();
    for (const auto kind :
         {cli::PreviewInput::Kind::PointerDown, cli::PreviewInput::Kind::PointerUp}) {
        cli::PreviewInput input;
        input.kind = kind;
        input.x = bounds.x + bounds.width * 0.5f;
        input.y = bounds.y + bounds.height * 0.5f;
        (void)session.dispatch(input);
    }
}

void key(cli::PreviewSession& session, ui::KeyCode code) {
    send(session, cli::PreviewInput::Kind::KeyDown, code);
    send(session, cli::PreviewInput::Kind::KeyUp, code);
}

void type(cli::PreviewSession& session, std::string text) {
    send(session, cli::PreviewInput::Kind::Text, 0, std::move(text));
}

ui::style::CompiledStyleSheet sheet_for_rows() {
    return ui::style::compile_stylesheet("View { display: flex; flex-direction: column; }\n"
                                         "Text { display: block; height: 24px; font-size: 16px; }\n"
                                         "TextInput { width: 200px; height: 24px; }\n"
                                         "Button { width: 120px; height: 32px; }\n");
}

void test_rows_keep_their_field_as_they_move() {
    auto evaluated = cli::evaluate_source(kSource, "ui/Preview.tsx", "preview", "Edit");
    if (!expect(evaluated.has_value(),
                "the rows evaluate: " + (evaluated ? std::string() : evaluated.error().detail))) {
        return;
    }
    const ui::style::CompiledStyleSheet sheet = sheet_for_rows();
    cli::PreviewSession::Options options;
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, options);
    if (!expect(session.built(), "the rows build: " + session.build_error())) {
        return;
    }
    focus_field(session, 1);
    key(session, ui::key::kEnd);
    type(session, "22");
    key(session, ui::key::kArrowLeft);
    expect(fields(session) == "alpha beta22 gamma ", "beta typed, got " + fields(session));

    // The buttons are clicked by dispatch so the focus stays on the field.
    (void)session.click(7001);
    expect(fields(session) == "beta22 gamma ", "after a removal, got " + fields(session));
    focus_field(session, 0);
    key(session, ui::key::kEnd);
    type(session, "!");
    expect(fields(session) == "beta22! gamma ", "the moved row edits, got " + fields(session));
    (void)session.click(7002);
    expect(fields(session) == "gamma beta22! ", "after a rotate, got " + fields(session));
}

constexpr const char* kFormSource = R"(
import { Form, Field } from "tessera-ui";
function Row({ title }: { title: string }) {
  return (
    <View>
      <Form initial={["name=seed"]}>
        <Field name="name" required><TextInput /></Field>
      </Form>
    </View>
  );
}

export function Edit(): Node {
  const [items, setItems] = useState<string[]>(["alpha", "beta", "gamma"]);
  return (
    <View>
      <Button automationId="7001" label="drop" onClick={() => setItems(items.slice(1))} />
      {items.map((item) => (
        <Row key={item} title={item} />
      ))}
    </View>
  );
}
)";

// A row that owns a `Form`: its controller's value follows the row too.
void test_a_row_form_follows_its_row() {
    auto evaluated = cli::evaluate_source(kFormSource, "ui/Preview.tsx", "preview", "Edit");
    if (!expect(evaluated.has_value(),
                "the row forms evaluate: " +
                    (evaluated ? std::string() : evaluated.error().detail))) {
        return;
    }
    const ui::style::CompiledStyleSheet sheet = sheet_for_rows();
    cli::PreviewSession::Options options;
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, options);
    if (!expect(session.built(), "the row forms build: " + session.build_error())) {
        return;
    }
    focus_field(session, 1);
    key(session, ui::key::kEnd);
    type(session, "7");
    expect(fields(session) == "seed seed7 seed ", "beta typed, got " + fields(session));
    (void)session.click(7001);
    expect(fields(session) == "seed7 seed ", "after a removal, got " + fields(session));
}

} // namespace

int main() {
    test_a_row_form_follows_its_row();
    test_rows_keep_their_field_as_they_move();
    if (failures != 0) {
        tessera::testing::err() << "scene_row_instances: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "scene_row_instances: ok\n";
    return 0;
}
