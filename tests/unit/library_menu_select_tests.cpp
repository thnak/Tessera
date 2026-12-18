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

#include <algorithm>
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

// ADR-100: whether any handler holds a stopPropagation action, also inside an if branch.
bool actions_stop(const std::vector<ir::Action>& actions) {
    for (const ir::Action& action : actions) {
        if (action.kind == ir::ActionKind::StopPropagation || actions_stop(action.then_actions) ||
            actions_stop(action.else_actions)) {
            return true;
        }
    }
    return false;
}

bool has_stop(const std::vector<ir::Handler>& handlers) {
    for (const ir::Handler& handler : handlers) {
        if (actions_stop(handler.actions)) {
            return true;
        }
    }
    return false;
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

// Whether `expr` carries the Dialog `flush` conditional: a template part whose test is the
// `flush` prop ref and whose then branch is the flush class (docs/specs/components/Dialog.md).
bool expr_carries_flush(const ir::Expr& expr) {
    if (expr.kind == ir::ExprKind::Template) {
        for (const ir::TemplatePart& part : expr.parts) {
            if (part.expr != nullptr && expr_carries_flush(*part.expr)) {
                return true;
            }
        }
    }
    if (expr.kind == ir::ExprKind::Conditional && expr.operands.size() == 3) {
        const ir::Expr& test = *expr.operands[0];
        const ir::Expr& then_branch = *expr.operands[1];
        const auto* text = std::get_if<std::string>(&then_branch.literal);
        return test.kind == ir::ExprKind::Ref && test.id == "prop::flush" &&
               then_branch.kind == ir::ExprKind::Literal && text != nullptr &&
               *text == "tdlg-flush";
    }
    for (const ir::ExprPtr& operand : expr.operands) {
        if (operand != nullptr && expr_carries_flush(*operand)) {
            return true;
        }
    }
    return false;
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
        <MenuItem label="Share" submenu>
          <MenuItem label="Email" onSelect={() => setPicked("email")} />
          <MenuItem label="Link" />
        </MenuItem>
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
        // ADR-100: the submenu is one Overlay inside the item; a disabled or submenu click stops
        // propagation so the parent popup's close never runs; the popup placement follows `align`.
        if (module) {
            const ir::Component* item = component(*module, "MenuItem");
            if (item != nullptr) {
                const ir::Node* sub = find_kind(item->root, ir::NodeKind::Overlay);
                check(sub != nullptr && literal_prop(*sub, "side") == "end" &&
                          literal_prop(*sub, "align") == "start" &&
                          literal_prop(*sub, "layer") == "overlay",
                      "a submenu opens to the end side of its item");
                check(sub != nullptr && sub->children.size() == 1 &&
                          literal_prop(sub->children.front(), "role") == "menu",
                      "the submenu popup is a menu");
                check(item->handlers.size() >= 2 && has_stop(item->handlers),
                      "an item click stops propagation for a disabled or submenu item");
                check(literal_prop(item->root, "aria-haspopup").empty() &&
                          item->root.props.count("aria-haspopup") == 1,
                      "aria-haspopup is an expression on the item");
                // Issue #1890: hover intent is the useMenuAim behavior over the item and its
                // submenu panel, and its outputs are effect dependencies.
                check(item->behaviors.size() == 1 && item->behaviors.front().hook == "useMenuAim" &&
                          item->behaviors.front().behavior == "menu_aim" &&
                          item->behaviors.front().targets.size() == 2,
                      "MenuItem attaches useMenuAim to its item and submenu panel");
                bool leaving_dep = false;
                for (const ir::Effect& effect : item->effects) {
                    for (const std::string& dep : effect.deps) {
                        leaving_dep =
                            leaving_dep || dep.find("beh::aim.leaving") != std::string::npos;
                    }
                }
                check(leaving_dep, "MenuItem's aim effect depends on the leaving output");
            }
            const ir::Component* menu = component(*module, "Menu");
            const ir::Node* overlay =
                menu != nullptr ? find_kind(menu->root, ir::NodeKind::Overlay) : nullptr;
            check(overlay != nullptr && literal_prop(*overlay, "align").empty() &&
                      overlay->props.count("align") == 1,
                  "the Menu's align is a prop, not a literal");
            check(menu != nullptr && find_kind(menu->root, ir::NodeKind::View) != nullptr &&
                      literal_prop(*find_kind(menu->root, ir::NodeKind::View), "aria-haspopup")
                          .empty(),
                  "the Menu trigger carries aria-haspopup");
        }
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
                      {"tsel-opt-enabled", "tsel-opt-off", "tsel-opt-shown"});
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
        // ADR-100: the typing filter is a string predicate on each row's `hidden`, and the
        // chevron says it opens a listbox.
        if (module) {
            std::string json = ir::write_ir_json(*module);
            json.erase(std::remove(json.begin(), json.end(), ' '), json.end());
            check(json.find("\"callee\":\"includes\"") != std::string::npos &&
                      json.find("\"callee\":\"toLowerCase\"") != std::string::npos,
                  "each row's hidden is an includes over lowercased text");
        }
        check_classes("ComboBox.tsx", "combobox.css", "tcbx", {"tcbx-closed", "tcbx-enabled"});
    }
    // Dialog, Popover and Tooltip (ADR-100): the dismissal flags and the placement are props, so
    // the Overlay carries expressions where it carried literals, and the module still generates.
    // Dialog `flush`: a flushed Dialog around a DialogHeroHeader, so the hero band can bleed.
    {
        Project project;
        for (const char* file : {"Dialog.tsx", "DialogHeroHeader.tsx", "Popover.tsx", "Tooltip.tsx",
                                 "Button.tsx", "Spinner.tsx", "Icon.tsx", "icons/IconGlyph.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/OverlayPage.tsx", R"(
import { Dialog } from "./Dialog";
import { DialogHeroHeader } from "./DialogHeroHeader";
import { Popover } from "./Popover";
import { Tooltip } from "./Tooltip";
import { useState } from "tessera";
export function OverlayPage() {
  const [open, setOpen] = useState<bool>(true);
  return (
    <View>
      <Dialog open={open} title="Delete?" dismissOnEscape={false} onClose={() => setOpen(false)}>
        <Text>Gone for good.</Text>
      </Dialog>
      <Dialog open={open} title="Welcome" flush onClose={() => setOpen(false)}>
        <DialogHeroHeader title="Welcome" tone="accent">
          <Text>Art</Text>
        </DialogHeroHeader>
      </Dialog>
      <Popover label="Details" triggerLabel="More" side="end" align="center" gap={10}>
        <Text>Panel</Text>
      </Popover>
      <Tooltip text="Hint" side="bottom"><Text>Hover</Text></Tooltip>
    </View>
  );
}
)"));
        const auto module = pipeline(project, "overlays");
        if (module) {
            const auto expression_props = [&](const char* name,
                                              std::initializer_list<const char*> props) {
                const ir::Component* c = component(*module, name);
                const ir::Node* overlay =
                    c != nullptr ? find_kind(c->root, ir::NodeKind::Overlay) : nullptr;
                check(overlay != nullptr, std::string(name) + " has its Overlay");
                for (const char* prop : props) {
                    check(overlay != nullptr && overlay->props.count(prop) == 1 &&
                              literal_prop(*overlay, prop).empty() &&
                              overlay->props.at(prop)->kind != ir::ExprKind::Literal,
                          std::string(name) + ": " + prop + " is an expression");
                }
            };
            expression_props("Dialog", {"dismissOnEscape", "dismissOnOutside"});
            expression_props("Popover", {"side", "align", "gap"});
            expression_props("Tooltip", {"side"});
            const ir::Component* dialog = component(*module, "Dialog");
            const ir::Node* overlay =
                dialog != nullptr ? find_kind(dialog->root, ir::NodeKind::Overlay) : nullptr;
            check(overlay != nullptr && literal_prop(*overlay, "layer") == "modal",
                  "a Dialog stays on the modal layer");
            const ir::Node* box = overlay != nullptr && overlay->children.size() == 1
                                      ? &overlay->children.front()
                                      : nullptr;
            const auto box_class = box != nullptr ? box->props.find("className") : box->props.end();
            check(box != nullptr && box_class != box->props.end() && box_class->second &&
                      expr_carries_flush(*box_class->second),
                  "the Dialog box carries the flush class when flushed");
        }
        check_classes("Dialog.tsx", "dialog.css", "tdlg", {});
        check_classes("Popover.tsx", "popover.css", "tpop", {"tpop-closed"});
    }
    return jsx_test::finish("library menu select");
}
