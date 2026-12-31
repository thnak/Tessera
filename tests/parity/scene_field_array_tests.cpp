// SPDX-License-Identifier: MIT
//
// ADR-165 in the preview session: a field array behaves as the generated app does
// (tests/unit/field_array_app): seeding, edits that follow their row, the row buttons, submit
// validation and the values the handler reads.

#include "scene_evaluate.hpp"
#include "scene_preview.hpp"
#include "scene_session.hpp"
#include "tessera/testing/err_stream.hpp"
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
        tessera::testing::err() << "scene_field_array: " << message << "\n";
        ++failures;
    }
    return condition;
}

constexpr const char* kSource = R"(
import { useState } from "tessera";
import { Field } from "tessera-ui/Field";
import { FieldArray } from "tessera-ui/FieldArray";
import { Form } from "tessera-ui/Form";

export function Friends() {
  const [got, setGot] = useState<string>("none");
  return (
    <View>
      <Form
        initial={{ friends: ["jared", "ian"] }}
        onSubmit={(data) => setGot(data.friends.reduce((all, one) => `${all}${one},`, ""))}
      >
        <FieldArray name="friends">
          {(friends) => (
            <View>
              {friends.map((friend, index) => (
                <View key={friend.id}>
                  <Field name={`friends.${index}`} required={true}>
                    <TextInput />
                  </Field>
                  <Button label="-" onClick={() => friends.remove(index)} />
                  <Button label="+" onClick={() => friends.insert(index, "")} />
                </View>
              ))}
              {friends.length === 0 && (
                <Button automationId="4001" label="add" onClick={() => friends.append("x")} />
              )}
            </View>
          )}
        </FieldArray>
        <button type="submit" automationId="4002">Submit</button>
        <button type="reset" automationId="4003">Reset</button>
      </Form>
      <Text automationId="4004">{got}</Text>
    </View>
  );
}
)";

// The `index`th node of one element kind, in document order.
const ui::Node* nth(const ui::Node& node, std::string_view kind, std::string_view label,
                    int& index) {
    const bool labelled = label.empty() ||
                          (!node.children().empty() && node.children().front()->paint_data() &&
                           node.children().front()->paint_data()->text == label) ||
                          (node.paint_data() && node.paint_data()->text == label);
    if (node.element_kind() == kind && labelled && index-- == 0) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const ui::Node* found = nth(*child, kind, label, index)) {
            return found;
        }
    }
    return nullptr;
}

std::string fields(const cli::PreviewSession& session) {
    std::string all;
    for (int i = 0;; ++i) {
        int index = i;
        const ui::Node* node = nth(session.root(), "TextInput", {}, index);
        if (node == nullptr) {
            return all;
        }
        all += node->paint_data() ? std::string(node->paint_data()->text) : std::string();
        all += '|';
    }
}

void click(cli::PreviewSession& session, const ui::Node* node) {
    if (!expect(node != nullptr, "the node to click exists")) {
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

void click_nth(cli::PreviewSession& session, std::string_view kind, std::string_view label,
               int index) {
    click(session, nth(session.root(), kind, label, index));
}

void type(cli::PreviewSession& session, std::string text) {
    cli::PreviewInput input;
    input.kind = cli::PreviewInput::Kind::Text;
    input.text = std::move(text);
    (void)session.dispatch(input);
}

std::string got(const cli::PreviewSession& session) {
    const std::uint64_t id = 4004;
    const auto find = [&](const auto& self, const ui::Node& node) -> const ui::Node* {
        if (node.automation_id() == id) {
            return &node;
        }
        for (const auto& child : node.children()) {
            if (const ui::Node* found = self(self, *child)) {
                return found;
            }
        }
        return nullptr;
    };
    const ui::Node* node = find(find, session.root());
    return node != nullptr && node->paint_data() ? std::string(node->paint_data()->text)
                                                 : std::string("?");
}

void test_field_array_runs_in_the_preview() {
    auto evaluated = cli::evaluate_source(kSource, "ui/Preview.tsx", "preview", "Friends");
    if (!expect(evaluated.has_value(),
                "it evaluates: " + (evaluated ? std::string() : evaluated.error().detail))) {
        return;
    }
    const ui::style::CompiledStyleSheet sheet =
        ui::style::compile_stylesheet("View { display: flex; flex-direction: column; }\n"
                                      "Text { display: block; height: 20px; font-size: 14px; }\n"
                                      "TextInput { width: 200px; height: 24px; }\n"
                                      "Button { width: 120px; height: 24px; }\n");
    cli::PreviewSession::Options options;
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, options);
    if (!expect(session.built(), "it builds: " + session.build_error())) {
        return;
    }
    expect(fields(session) == "jared|ian|", "seeded, got " + fields(session));
    click_nth(session, "TextInput", {}, 1);
    type(session, "!");
    expect(fields(session) == "jared|ian!|", "typed, got " + fields(session));
    click_nth(session, "Button", "-", 0);
    expect(fields(session) == "ian!|", "removed the first, got " + fields(session));
    click_nth(session, "Button", "+", 0);
    expect(fields(session) == "|ian!|", "inserted, got " + fields(session));
    click_nth(session, "Button", "Submit", 0);
    expect(got(session) == "none", "an empty required row blocks, got " + got(session));
    type(session, "bo");
    expect(fields(session) == "bo|ian!|", "the bad row had the focus, got " + fields(session));
    click_nth(session, "Button", "Submit", 0);
    expect(got(session) == "bo,ian!,", "the handler reads the values, got " + got(session));
    click_nth(session, "Button", "Reset", 0);
    expect(fields(session) == "jared|ian|", "reset, got " + fields(session));
    click_nth(session, "Button", "-", 0);
    click_nth(session, "Button", "-", 0);
    expect(fields(session).empty(), "all removed, got " + fields(session));
    click_nth(session, "Button", "add", 0);
    expect(fields(session) == "x|", "appended, got " + fields(session));
}

} // namespace

int main() {
    test_field_array_runs_in_the_preview();
    return failures == 0 ? 0 : 1;
}
