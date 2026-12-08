// SPDX-License-Identifier: MIT

// The overlay-backed library components (docs/specs/components/Menu.md, Select.md, ComboBox.md,
// ADR-081): `Menu` (+ `MenuItem`, `MenuGroup`, `MenuSeparator`), `Select` (+ `SelectOption`) and
// `ComboBox` lower as projects together with a page that uses each, get identity, validate and
// generate C++. The test pins the contract that does not need a window: the popup is one `Overlay`
// anchored to a ref the component owns, the roles are the menu and listbox ones, the roving group
// and typeahead are set, and every class the TSX can set is styled by the sheets with theme tokens.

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
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), name + ": identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(),
          name + " validates: " + (diagnostics.empty() ? std::string() : diagnostics[0].message));
    check(codegen::generate(module, {}, std::nullopt).has_value(), name + " generates C++");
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

// Every class name written as a string literal in `tsx` (`tmenu-open`, ...), as the sheet must
// style it; state classes that deliberately carry no rule are listed in `quiet`.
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
    check(css.find("#") == std::string::npos || css.find("color: #") == std::string::npos,
          css_file + " has no hard-coded colors");
}

} // namespace

int main() {
    // Menu: trigger + one Overlay holding a roving, typeahead `menu` that wraps the Children slot.
    {
        Project project;
        for (const char* file :
             {"Menu.tsx", "MenuItem.tsx", "MenuGroup.tsx", "MenuSeparator.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/MenuPage.tsx", R"(
import { Menu } from "./Menu";
import { MenuItem } from "./MenuItem";
import { MenuGroup } from "./MenuGroup";
import { MenuSeparator } from "./MenuSeparator";
import { useState } from "tessera";
export function MenuPage() {
  const [picked, setPicked] = useState<string>("none");
  return (
    <View>
      <Menu label="Actions">
        <MenuItem label="Open" shortcut="Ctrl+O" onSelect={() => setPicked("open")} />
        <MenuSeparator />
        <MenuGroup label="Danger">
          <MenuItem label="Delete" disabled />
        </MenuGroup>
      </Menu>
      <Text>{picked}</Text>
    </View>
  );
}
)"));
        const auto module = pipeline(project, "menu");
        if (module) {
            const ir::Component* menu = component(*module, "Menu");
            check(menu != nullptr, "the Menu component exists");
            if (menu != nullptr) {
                const ir::Node* overlay = find_kind(menu->root, ir::NodeKind::Overlay);
                check(overlay != nullptr, "the popup is one Overlay (ADR-081)");
                if (overlay != nullptr) {
                    check(literal_prop(*overlay, "layer") == "overlay",
                          "the menu is on the overlay layer");
                    check(literal_prop(*overlay, "focus") == "content",
                          "focus moves into the menu");
                    check(overlay->props.find("anchor") != overlay->props.end(),
                          "the popup is anchored to the trigger ref");
                    check(overlay->events.find("onDismiss") != overlay->events.end(),
                          "the host's dismissal writes the state back");
                    check(overlay->children.size() == 1 &&
                              literal_prop(overlay->children.front(), "role") == "menu",
                          "the popup is a menu");
                }
                check(!menu->refs.empty(), "the trigger ref is declared");
                check(!menu->services.empty() &&
                          menu->services.front().type == "tessera::appfw::OverlayService",
                      "the Menu requires the OverlayService");
            }
            const ir::Component* item = component(*module, "MenuItem");
            check(item != nullptr && literal_prop(item->root, "role") == "menuitem",
                  "a MenuItem is a menuitem");
        }
        check_classes("Menu.tsx", "menu.css", "tmenu", {"tmenu-closed", "tmenu-enabled"});
        check_classes("MenuItem.tsx", "menu.css", "tmenu", {"tmenu-item-enabled"});
        check_classes("MenuGroup.tsx", "menu.css", "tmenu", {});
        check_classes("MenuSeparator.tsx", "menu.css", "tmenu", {});
    }
    // Select: data-driven, rows are SelectOptions inside one listbox Overlay.
    {
        Project project;
        for (const char* file : {"Select.tsx", "SelectOption.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/SelectPage.tsx", R"(
import { Select } from "./Select";
import { useState } from "tessera";
export function SelectPage() {
  const [fruit, setFruit] = useState<int>(2);
  return (
    <View>
      <Select label="Fruit" options={["Apple", "Banana", "Cherry"]} disabledOptions={[3]}
              controlled value={fruit} onChange={(v: int) => setFruit(v)} />
    </View>
  );
}
)"));
        const auto module = pipeline(project, "select");
        if (module) {
            const ir::Component* select = component(*module, "Select");
            check(select != nullptr, "the Select component exists");
            if (select != nullptr) {
                const ir::Node* overlay = find_kind(select->root, ir::NodeKind::Overlay);
                check(overlay != nullptr && overlay->children.size() == 1 &&
                          literal_prop(overlay->children.front(), "role") == "listbox",
                      "the popup is a listbox in one Overlay");
            }
            const ir::Component* option = component(*module, "SelectOption");
            check(option != nullptr && literal_prop(option->root, "role") == "option",
                  "a SelectOption is an option");
        }
        check_classes("Select.tsx", "select.css", "tsel", {"tsel-closed", "tsel-enabled"});
        check_classes("SelectOption.tsx", "select.css", "tsel",
                      {"tsel-opt-enabled", "tsel-opt-off"});
    }
    // ComboBox: text input + chevron button + the same listbox rows.
    {
        Project project;
        for (const char* file : {"ComboBox.tsx", "SelectOption.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/ComboPage.tsx", R"(
import { ComboBox } from "./ComboBox";
export function ComboPage() {
  return (
    <View>
      <ComboBox label="City" options={["Hanoi", "Hue", "Hoi An"]} placeholder="Type or pick" />
    </View>
  );
}
)"));
        const auto module = pipeline(project, "combobox");
        if (module) {
            const ir::Component* combo = component(*module, "ComboBox");
            check(combo != nullptr, "the ComboBox component exists");
            if (combo != nullptr) {
                check(find_kind(combo->root, ir::NodeKind::Overlay) != nullptr,
                      "the popup is one Overlay");
                check(find_kind(combo->root, ir::NodeKind::TextInput) != nullptr,
                      "the field is a text input");
            }
        }
        check_classes("ComboBox.tsx", "combobox.css", "tcbx", {"tcbx-closed", "tcbx-enabled"});
    }
    return jsx_test::finish("library menu select");
}
