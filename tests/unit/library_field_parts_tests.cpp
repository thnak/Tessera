// SPDX-License-Identifier: MIT

// FieldLabel and FieldStatus (issue #1386, ADR-132, docs/specs/components/FieldLabel.md and
// FieldStatus.md): the field parts are multi-root library components, and Field, TextField and
// TextAreaField compose them without changing their scene trees. The package sources lower,
// validate and generate C++, and the preview tree of each field is the tree the hand-written
// version built: the label line, the control (or the caller's widget) and the status lines, all
// direct children of the field container, with no wrapper node.

#include "scene_dynamic_test_support.hpp"
#include "scene_project.hpp"
#include "tessera/ui/scene/node.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef TESSERA_LIBRARY_DIR
#error "TESSERA_LIBRARY_DIR must be defined by the build"
#endif

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace test = scene_dynamic_test;
namespace ui = tessera::ui;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "library_field_parts: " << message << "\n";
        ++g_failures;
    }
}

std::string read(const std::string& name) {
    std::ifstream in(std::string(TESSERA_LIBRARY_DIR) + "/" + name, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    expect(!text.empty(), name + " is readable");
    return text;
}

// The page: each field component once, with the status lines the hand-written trees showed.
constexpr std::string_view kPage = R"(import { TextChangeEvent, useState } from "tessera";
import { Field } from "./Field";
import { TextField } from "./TextField";
import { TextAreaField } from "./TextAreaField";
export function Page() {
  const [seen, setSeen] = useState<string>("");
  return (
    <View className="page">
      <TextField label="Name" helper="Your name" />
      <TextAreaField label="Bio" error="Too short" />
      <Field name="email" label="Email" value="a@b.c" error="" onValidate={(e: TextChangeEvent) => setSeen(e.value)}>
        <TextInput className="widget" aria-label="Email" />
      </Field>
    </View>
  );
}
)";

// The class names of a node's children, `-` for a node without one (an instance host).
std::string classes(const ui::Node& node) {
    std::string out;
    for (const auto& child : node.children()) {
        const std::string_view name = child->class_name();
        out += (out.empty() ? "" : "|") + std::string(name.empty() ? "-" : name);
    }
    return out;
}

void test_field_trees() {
    const std::vector<std::pair<std::string, std::string>> files = {
        {"ui/FieldLabel.tsx", read("FieldLabel.tsx")},
        {"ui/FieldStatus.tsx", read("FieldStatus.tsx")},
        {"ui/Field.tsx", read("Field.tsx")},
        {"ui/TextField.tsx", read("TextField.tsx")},
        {"ui/TextAreaField.tsx", read("TextAreaField.tsx")},
        {"ui/Page.tsx", std::string(kPage)},
    };
    std::vector<cli::ProjectFile> sources;
    for (const auto& [path, text] : files) {
        sources.push_back(cli::ProjectFile{path, text});
    }
    cli::ProjectInput project;
    project.sources = sources;
    project.entry = "ui/Page.tsx";
    cli::PreparedScene scene =
        cli::prepare_scene(project, test::options_for("ui/Page.tsx"), "Page");
    expect(scene.error.empty(), "the field page prepares: " + scene.error);
    if (!scene.error.empty() || scene.root == nullptr || scene.root->children().empty()) {
        return;
    }
    // page > [TextField host, TextAreaField host, Field host]; each host holds the field container.
    const ui::Node& page = *scene.root->children()[0];
    expect(page.children().size() == 3, "three field instances: " + classes(page));
    if (page.children().size() != 3) {
        return;
    }
    const auto container = [&](std::size_t index) -> const ui::Node& {
        return *page.children()[index]->children()[0];
    };
    expect(classes(container(0)) == "ttf-label|ttf-input|ttf-help",
           "TextField: label, input and the help line, no wrapper: " + classes(container(0)));
    expect(classes(container(1)) == "ttf-label|ttf-area|ttf-error",
           "TextAreaField: label, area and the error line: " + classes(container(1)));
    expect(container(2).class_name() == "field" && classes(container(2)) == "-|-|-|widget",
           "Field: label, value, error, then the widget: " + classes(container(2)));
    std::string error;
    const std::string texts = test::join(test::texts(test::snapshot_of(scene, error)));
    expect(texts.find("Name | Your name") != std::string::npos &&
               texts.find("Bio | Too short") != std::string::npos &&
               texts.find("Email | a@b.c") != std::string::npos,
           "the label and status texts are painted in order: " + texts);
}

} // namespace

int main() {
    test_field_trees();
    if (g_failures != 0) {
        std::cerr << g_failures << " library field parts check(s) failed\n";
        return 1;
    }
    std::cout << "library field parts tests passed\n";
    return 0;
}
