// SPDX-License-Identifier: MIT

// The forms-inputs library components (docs/specs/components/InputGroup.md, Typeahead.md,
// Tokenizer.md, ListInput.md, FileInput.md, CircleCheckIndicator.md): each lowers as a project
// together with a page that uses it, gets identity, validates and generates C++. The test pins the
// contract that does not need a window: the roles, the overlay popups of Typeahead and Tokenizer,
// and that every class the TSX can set is styled by its sheet with theme tokens only.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <regex>
#include <set>
#include <string>
#include <utility>

#ifndef TESSERA_LIBRARY_DIR
#error "TESSERA_LIBRARY_DIR must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

const std::string kDir = TESSERA_LIBRARY_DIR;

std::string read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void add_file(Project& project, const std::string& relative) {
    std::string text = read(kDir + "/" + relative);
    check(!text.empty(), relative + " is readable");
    project.add(parse_file("packages/tessera-ui/" + relative, std::move(text)));
}

const ir::Node* find_kind(const ir::Node& node, ir::NodeKind kind) {
    if (node.kind == kind) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_kind(child, kind)) {
            return found;
        }
    }
    return nullptr;
}

std::string literal_prop(const ir::Node& node, const char* name) {
    const auto found = node.props.find(name);
    if (found == node.props.end() || !found->second ||
        found->second->kind != ir::ExprKind::Literal) {
        return {};
    }
    const auto* text = std::get_if<std::string>(&found->second->literal);
    return text == nullptr ? std::string() : *text;
}

std::optional<ir::IrModule> pipeline(const Project& project, const std::string& name) {
    auto result = project.lower(name);
    check(result.has_value(), name + " lowers: " + first_message(result));
    if (!result) {
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), name + ": identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(),
          name + " validates: " + (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const auto generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(),
          name + " generates C++: " + (generated ? std::string() : generated.error().front()));
    return module;
}

const ir::Component* component(const ir::IrModule& module, std::string_view name) {
    for (const ir::Component& c : module.components) {
        if (c.name == name) {
            return &c;
        }
    }
    return nullptr;
}

// Every class name written as a string literal in `tsx` (`ttk-open`, ...), as the sheet must style
// it; state classes that deliberately carry no rule are listed in `quiet`.
void check_classes(const std::string& tsx_file, const std::string& css_file,
                   const std::string& prefix, const std::set<std::string>& quiet) {
    const std::string tsx = read(kDir + "/" + tsx_file);
    const std::string css = read(kDir + "/" + css_file);
    check(!css.empty(), css_file + " is readable");
    const std::regex word("\\b(" + prefix + "[a-z-]*)");
    std::set<std::string> seen;
    for (auto it = std::sregex_iterator(tsx.begin(), tsx.end(), word); it != std::sregex_iterator();
         ++it) {
        seen.insert((*it)[1].str());
    }
    for (const std::string& name : seen) {
        if (quiet.count(name) != 0 || name.back() == '-') {
            continue;
        }
        check(css.find("." + name) != std::string::npos, css_file + " styles ." + name);
    }
    check(css.find("var(--") != std::string::npos, css_file + " uses theme tokens");
    check(css.find("color: #") == std::string::npos, css_file + " has no hard-coded colors");
}

void check_overlay_picker(const ir::IrModule& module, const char* name) {
    const ir::Component* c = component(module, name);
    check(c != nullptr, std::string("the ") + name + " component exists");
    if (c == nullptr) {
        return;
    }
    const ir::Node* overlay = find_kind(c->root, ir::NodeKind::Overlay);
    check(overlay != nullptr, std::string(name) + ": the popup is one Overlay (ADR-081)");
    if (overlay != nullptr) {
        check(literal_prop(*overlay, "layer") == "overlay", std::string(name) + ": overlay layer");
        check(literal_prop(*overlay, "focus") == "content", std::string(name) + ": focus moves in");
        check(overlay->props.count("anchor") == 1, std::string(name) + ": anchored to the field");
        check(overlay->events.count("onDismiss") == 1, std::string(name) + ": dismissal handled");
        check(overlay->children.size() == 1 &&
                  literal_prop(overlay->children.front(), "role") == "listbox",
              std::string(name) + ": the popup is a listbox");
    }
    check(!c->refs.empty(), std::string(name) + ": the field ref is declared");
}

} // namespace

int main() {
    {
        Project project;
        for (const char* file :
             {"InputGroup.tsx", "CircleCheckIndicator.tsx", "Indicator.tsx", "FileInput.tsx",
              "Icon.tsx", "icons/IconGlyph.tsx", "Spinner.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/FormsPage.tsx", R"(
import { InputGroup } from "./InputGroup";
import { CircleCheckIndicator } from "./CircleCheckIndicator";
import { FileInput } from "./FileInput";
import { useState } from "tessera";
export function FormsPage() {
  const [picked, setPicked] = useState<bool>(false);
  return (
    <View>
      <InputGroup label="Website" prefixText="https://" suffixText=".com" error="Taken" />
      <CircleCheckIndicator checked={picked} label="Done" />
      <FileInput label="Resume" fileName="a.pdf" onBrowse={() => setPicked(true)} onClear={() => setPicked(false)} />
    </View>
  );
}
)"));
        const auto module = pipeline(project, "forms_basic");
        if (module) {
            const ir::Component* group = component(*module, "InputGroup");
            check(group != nullptr && find_kind(group->root, ir::NodeKind::TextInput) != nullptr,
                  "InputGroup holds one TextInput");
            const ir::Component* file = component(*module, "FileInput");
            check(file != nullptr, "the FileInput component exists");
        }
        check_classes("InputGroup.tsx", "input-group.css", "tigr", {"tigr-valid", "tigr-enabled"});
        check_classes("CircleCheckIndicator.tsx", "circle-check.css", "tcci", {});
        check_classes("FileInput.tsx", "file-input.css", "tfin",
                      {"tfin-empty", "tfin-valid", "tfin-enabled"});
    }
    {
        Project project;
        for (const char* file : {"Typeahead.tsx", "Tokenizer.tsx", "TokenizerToken.tsx",
                                 "SelectOption.tsx", "Spinner.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/PickerPage.tsx", R"(
import { Typeahead } from "./Typeahead";
import { Tokenizer } from "./Tokenizer";
import { useState } from "tessera";
export function PickerPage() {
  const [n, setN] = useState<int>(0);
  return (
    <View>
      <Typeahead label="City" options={["Hanoi", "Hue"]} groups={["North", "Centre"]} disabledOptions={[2]} onChange={(v: int) => setN(v)} />
      <Tokenizer label="Tags" tokens={["Bug"]} suggestions={["Bug", "Docs"]} onAdd={(v: int) => setN(v)} onRemove={(v: int) => setN(v)} onClear={() => setN(0)} />
    </View>
  );
}
)"));
        const auto module = pipeline(project, "forms_pickers");
        if (module) {
            check_overlay_picker(*module, "Typeahead");
            check_overlay_picker(*module, "Tokenizer");
        }
        check_classes("Typeahead.tsx", "typeahead.css", "ttyp",
                      {"ttyp-closed", "ttyp-free", "ttyp-enabled"});
        check_classes("Tokenizer.tsx", "tokenizer.css", "ttk", {"ttk-closed", "ttk-enabled"});
        check_classes("TokenizerToken.tsx", "tokenizer.css", "ttk", {"ttk-token-enabled"});
    }
    {
        Project project;
        for (const char* file : {"ListInput.tsx", "ListInputRow.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/ListPage.tsx", R"(
import { ListInput } from "./ListInput";
import { useState } from "tessera";
export function ListPage() {
  const [n, setN] = useState<int>(0);
  return (
    <View>
      <ListInput label="Hosts" items={["a", "b"]} max={3} onAdd={() => setN(n + 1)} onRemove={(i: int) => setN(i)} onMoveUp={(i: int) => setN(i)} onMoveDown={(i: int) => setN(i)} onEdit={(i: int) => setN(i)} />
    </View>
  );
}
)"));
        const auto module = pipeline(project, "forms_list");
        if (module) {
            const ir::Component* list = component(*module, "ListInput");
            check(list != nullptr && literal_prop(list->root, "role") == "group",
                  "ListInput is a group");
            const ir::Component* row = component(*module, "ListInputRow");
            check(row != nullptr && find_kind(row->root, ir::NodeKind::TextInput) != nullptr,
                  "a row holds one TextInput");
        }
        check_classes("ListInput.tsx", "list-input.css", "tlinp",
                      {"tlinp-valid", "tlinp-enabled", "tlinp-add-on"});
        check_classes("ListInputRow.tsx", "list-input.css", "tlinp",
                      {"tlinp-row-enabled", "tlinp-action-on"});
    }
    return jsx_test::finish("library forms inputs");
}
