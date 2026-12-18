// SPDX-License-Identifier: MIT

// The form selector library components (docs/specs/components/Selector.md, MultiSelector.md,
// ComplexSelector.md, TransferList.md, TransferListSelector.md, PowerSearch.md, ADR-064 tier 5):
// each lowers as a project together with a page that uses it, gets identity, validates and
// generates C++. The test pins the contract that does not need a window: the popups are one
// `Overlay` anchored to a ref the component owns, the roles are the listbox and option ones, the
// chosen set is a list state (ADR-111), and every class the TSX can set is styled by its sheet with
// theme tokens.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <initializer_list>
#include <iterator>
#include <optional>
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

// The overlay of `node` whose literal `layer` prop is `layer` ("overlay", "modal", ...).
const ir::Node* find_overlay(const ir::Node& node, const char* layer) {
    if (node.kind == ir::NodeKind::Overlay && literal_prop(node, "layer") == layer) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_overlay(child, layer)) {
            return found;
        }
    }
    return nullptr;
}

// The first node in `node`'s subtree with the literal `role` prop `role`.
const ir::Node* find_role(const ir::Node& node, const char* role) {
    if (literal_prop(node, "role") == role) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_role(child, role)) {
            return found;
        }
    }
    return nullptr;
}

// Lowers, assigns identity, validates and generates; returns the lowered module for inspection.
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
    module.types = std::move(result->types);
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

// Every class name written with `prefix` in `tsx_file` must be styled by one of `css_files`; state
// classes that deliberately carry no rule are listed in `quiet`.
void check_classes(const std::string& tsx_file, std::initializer_list<const char*> css_files,
                   const std::string& prefix, const std::set<std::string>& quiet) {
    const std::string tsx = read(kDir + "/" + tsx_file);
    std::string css;
    for (const char* file : css_files) {
        const std::string text = read(kDir + "/" + file);
        check(!text.empty(), std::string(file) + " is readable");
        check(text.find("var(--") != std::string::npos, std::string(file) + " uses theme tokens");
        check(text.find("color: #") == std::string::npos,
              std::string(file) + " has no hard-coded colors");
        css += text;
    }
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
        check(css.find("." + name) != std::string::npos,
              tsx_file + " class ." + name + " is styled");
    }
}

// One lowering check: the component exists, holds one overlay-layer Overlay of a `listbox` or a
// plain popup body, and owns the anchor ref.
void check_overlay(const ir::IrModule& module, const char* name, const char* popup_role) {
    const ir::Component* c = component(module, name);
    check(c != nullptr, std::string("the ") + name + " component exists");
    if (c == nullptr) {
        return;
    }
    const ir::Node* overlay = find_overlay(c->root, "overlay");
    check(overlay != nullptr && overlay->children.size() == 1,
          std::string(name) + ": the popup is one overlay-layer Overlay");
    if (overlay != nullptr && overlay->children.size() == 1) {
        check(overlay->props.find("anchor") != overlay->props.end(),
              std::string(name) + ": anchored to the trigger ref");
        check(overlay->events.find("onDismiss") != overlay->events.end(),
              std::string(name) + ": the host's dismissal writes the state back");
        const bool direct = literal_prop(overlay->children.front(), "role") == popup_role;
        const bool wrapped = find_role(overlay->children.front(), popup_role) != nullptr;
        check(direct || wrapped, std::string(name) + ": the popup role is " + popup_role);
    }
    check(!c->refs.empty(), std::string(name) + ": the trigger ref is declared");
}

// The touch variant (issue #1618): a second Overlay on the modal layer against the bottom edge,
// with no anchor, a region sheet child and the dismissal written back.
void check_sheet(const ir::IrModule& module, const char* name) {
    const ir::Component* c = component(module, name);
    if (c == nullptr) {
        return;
    }
    bool has_sheet_prop = false;
    for (const ir::Prop& prop : c->props) {
        has_sheet_prop = has_sheet_prop || (prop.name == "sheet" && prop.type == "bool");
    }
    check(has_sheet_prop, std::string(name) + ": exposes the `sheet` bool prop");
    const ir::Node* sheet = find_overlay(c->root, "modal");
    check(sheet != nullptr, std::string(name) + ": the touch sheet is a modal Overlay");
    if (sheet == nullptr) {
        return;
    }
    check(literal_prop(*sheet, "side") == "bottom", std::string(name) + ": sheet side is bottom");
    check(sheet->props.find("anchor") == sheet->props.end(),
          std::string(name) + ": the sheet is window-anchored");
    check(sheet->events.find("onDismiss") != sheet->events.end(),
          std::string(name) + ": the sheet dismissal writes the state back");
    check(sheet->props.find("open") != sheet->props.end() &&
              sheet->props.at("open")->kind != ir::ExprKind::Literal,
          std::string(name) + ": the sheet open is an expression (the `sheet` gate)");
    check(sheet->children.size() == 1 && literal_prop(sheet->children.front(), "role") == "region",
          std::string(name) + ": the sheet body is a region");
}

} // namespace

int main() {
    // Selector composes Select (sized trigger).
    {
        Project project;
        for (const char* file : {"Selector.tsx", "Select.tsx", "SelectOption.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/SelectorPage.tsx", R"(
import { Selector } from "./Selector";
export function SelectorPage() {
  return (
    <View>
      <Selector label="Fruit" options={["Apple", "Banana", "Cherry"]} disabledOptions={[3]} size="sm" />
      <Selector label="Size" options={["S", "M"]} placeholder="Pick" size="lg" defaultValue={2} />
    </View>
  );
}
)"));
        const auto module = pipeline(project, "selector");
        if (module) {
            check(component(*module, "Selector") != nullptr, "the Selector component exists");
            check_overlay(*module, "Select", "listbox");
        }
        check_classes("Selector.tsx", {"selector.css", "select.css"}, "tsl", {});
        const std::string css = read(kDir + "/selector.css");
        check(css.find(".tsl-sm") != std::string::npos &&
                  css.find(".tsl-md") != std::string::npos &&
                  css.find(".tsl-lg") != std::string::npos,
              "selector.css styles every size");
    }
    // MultiSelector: the chosen set is a Set<int> list state, rows are MultiSelectorOptions.
    {
        Project project;
        for (const char* file : {"MultiSelector.tsx", "MultiSelectorOption.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/MultiPage.tsx", R"(
import { MultiSelector } from "./MultiSelector";
import { useState } from "tessera";
export function MultiPage() {
  const [last, setLast] = useState<int>(0);
  return (
    <View>
      <MultiSelector label="Tags" options={["Bug", "Idea", "Docs"]} disabledOptions={[3]} clearable
          defaultValue={[1, 3, 99]} onChange={(p: int) => setLast(p)} />
      <MultiSelector label="Locked" options={["A"]} disabled />
      <MultiSelector label="Touch tags" options={["Bug", "Idea"]} sheet />
      <MultiSelector label="Controlled tags" options={["Bug", "Idea"]} value={[1]} controlled search
          onChange={(p: int) => setLast(p)} />
    </View>
  );
}
)"));
        const auto module = pipeline(project, "multiselector");
        if (module) {
            check_overlay(*module, "MultiSelector", "listbox");
            check_sheet(*module, "MultiSelector");
            const ir::Component* option = component(*module, "MultiSelectorOption");
            check(option != nullptr && literal_prop(option->root, "role") == "option",
                  "a MultiSelectorOption is an option");
        }
        check_classes("MultiSelector.tsx", {"multiselector.css"}, "tms",
                      {"tms-closed", "tms-enabled"});
        check_classes("MultiSelectorOption.tsx", {"multiselector.css"}, "tms",
                      {"tms-opt-off", "tms-opt-enabled"});
    }
    // ComplexSelector: a typed record option list (ADR-103) with a description line. The caller
    // passes record options three ways (issue #1610, ADR-134): object literals, a record list state
    // initialised with object literals, and a filter of that state.
    {
        Project project;
        for (const char* file : {"ComplexSelector.tsx", "ComplexSelectorOption.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/ComplexPage.tsx", R"(
import { ComplexSelector } from "./ComplexSelector";
import type { ComplexOptionRec } from "./ComplexSelector";
import { useState } from "tessera";
export function ComplexPage() {
  const [plans, setPlans] = useState<ComplexOptionRec[]>([
    { label: "Free", description: "For one person" },
    { label: "Pro", description: "" },
  ]);
  return (
    <View>
      <ComplexSelector label="Plan" defaultValue={2} />
      <ComplexSelector label="Tier" options={[{ label: "A", description: "first" }]} />
      <ComplexSelector label="Held" options={plans} />
      <ComplexSelector label="Described" options={plans.filter((p) => p.description !== "")} />
      <Text>{plans[1].label}</Text>
    </View>
  );
}
)"));
        const auto module = pipeline(project, "complexselector");
        if (module) {
            check_overlay(*module, "ComplexSelector", "listbox");
            const ir::Component* option = component(*module, "ComplexSelectorOption");
            check(option != nullptr && literal_prop(option->root, "role") == "option",
                  "a ComplexSelectorOption is an option");
        }
        check_classes("ComplexSelector.tsx", {"complexselector.css"}, "tcs",
                      {"tcs-closed", "tcs-enabled"});
        check_classes("ComplexSelectorOption.tsx", {"complexselector.css"}, "tcs",
                      {"tcs-opt-off", "tcs-opt-enabled"});
    }
    // TransferList: two roving listboxes, a Set<string> draft, optional Apply and Cancel.
    {
        Project project;
        for (const char* file : {"TransferList.tsx", "TransferListRow.tsx", "Button.tsx",
                                 "Spinner.tsx", "Icon.tsx", "icons/IconGlyph.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/TransferPage.tsx", R"(
import { TransferList } from "./TransferList";
import { useState } from "tessera";
export function TransferPage() {
  const [last, setLast] = useState<int>(0);
  return (
    <View>
      <TransferList label="Roles" items={["Admin", "Editor", "Viewer"]} defaultValue={["Editor"]} onChange={(p: int) => setLast(p)} />
      <TransferList label="Columns" items={["Name", "Email"]} footer searchable={false} />
      <TransferList label="Locked rows" items={["Admin", "Editor"]} value={["Editor"]} controlled
          disabledItems={[1]} addIcon="tabler:check" removeIcon="tabler:trash"
          moveUpIcon="tabler:chevron-right" moveDownIcon="tabler:chevron-right" />
    </View>
  );
}
)"));
        const auto module = pipeline(project, "transferlist");
        if (module) {
            const ir::Component* list = component(*module, "TransferList");
            check(list != nullptr, "the TransferList component exists");
            if (list != nullptr) {
                check(literal_prop(list->root, "role") == "group", "the list is a group");
                check(find_kind(list->root, ir::NodeKind::TextInput) != nullptr,
                      "the search is a text input");
            }
            const ir::Component* row = component(*module, "TransferListRow");
            check(row != nullptr && literal_prop(row->root, "role") == "option",
                  "a TransferListRow is an option");
        }
        check_classes("TransferList.tsx", {"transferlist.css"}, "xfl", {"xfl-enabled"});
        check_classes("TransferListRow.tsx", {"transferlist.css"}, "xfl",
                      {"xfl-row-shown", "xfl-row-enabled"});
    }
    // TransferListSelector: a trigger whose popup holds a footer TransferList.
    {
        Project project;
        for (const char* file :
             {"TransferListSelector.tsx", "TransferList.tsx", "TransferListRow.tsx", "Button.tsx",
              "Spinner.tsx", "Icon.tsx", "icons/IconGlyph.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/TlsPage.tsx", R"(
import { TransferListSelector } from "./TransferListSelector";
export function TlsPage() {
  return (
    <View>
      <TransferListSelector label="Members" description="Who can see this" items={["Ann", "Bao", "Chi"]} defaultValue={["Ann"]} />
      <TransferListSelector label="Touch members" items={["Ann", "Bao"]} defaultValue={["Bao"]} sheet />
    </View>
  );
}
)"));
        const auto module = pipeline(project, "transferlistselector");
        if (module) {
            check_overlay(*module, "TransferListSelector", "");
            check_sheet(*module, "TransferListSelector");
        }
        check_classes("TransferListSelector.tsx", {"transferlistselector.css"}, "ttls",
                      {"ttls-closed", "ttls-enabled"});
    }
    // PowerSearch: a list-state token row, an input, and token buttons.
    {
        Project project;
        for (const char* file : {"PowerSearch.tsx", "PowerSearchToken.tsx", "PowerSearchTokens.tsx",
                                 "PowerSearchEditor.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/PowerPage.tsx", R"(
import { PowerSearch } from "./PowerSearch";
import { useState } from "tessera";
export function PowerPage() {
  const [last, setLast] = useState<int>(0);
  return (
    <View>
      <PowerSearch label="Filters" fields={["status", "owner"]} operators={["is", "is not"]}
          values={["open", "closed"]} saveLabel="Apply filter" cancelLabel="Cancel filter"
          defaultValue={["archived"]} endContent={<Text>Saved</Text>} />
      <PowerSearch label="Touch filters" fields={["status"]} operators={["is"]}
          values={["open"]} defaultValue={["draft"]} endContent={<Text>Saved</Text>} sheet />
      <PowerSearch label="Owned filters" fields={["status"]} operators={["is"]} values={["open"]}
          controlled value={[{ label: "status:open", field: "status", op: "is", value: "open" }]}
          onAdd={(p: int) => setLast(p)} onRemove={(p: int) => setLast(p)} />
    </View>
  );
}
)"));
        const auto module = pipeline(project, "powersearch");
        if (module) {
            const ir::Component* search = component(*module, "PowerSearch");
            check(search != nullptr, "the PowerSearch component exists");
            if (search != nullptr) {
                check(literal_prop(search->root, "role") == "group", "the bar is a group");
                check(find_kind(search->root, ir::NodeKind::TextInput) != nullptr,
                      "the input is a text input");
            }
            check_sheet(*module, "PowerSearch");
        }
        check_classes("PowerSearch.tsx", {"powersearch.css"}, "tps", {"tps-enabled"});
        check_classes("PowerSearchToken.tsx", {"powersearch.css"}, "tps", {"tps-token-enabled"});
        check_classes("PowerSearchTokens.tsx", {"powersearch.css"}, "tps", {});
        check_classes("PowerSearchEditor.tsx", {"powersearch.css"}, "tps", {});
    }
    return jsx_test::finish("library form selectors");
}
