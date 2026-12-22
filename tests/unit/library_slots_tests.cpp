// SPDX-License-Identifier: MIT

// The slot-built library components (ADR-131): `Layout` (docs/specs/components/Layout.md) with its
// three named regions, `BottomSheetSwitcher` (BottomSheetSwitcher.md) with its indexed panels, and
// `DropdownMenu`/`MoreMenu`, which forward their children into `Menu`. Each lowers with a page,
// gets identity, validates and generates C++; the test pins the slot shape and that every class the
// TSX sets is styled by the sheets with theme tokens.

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
// style it; state classes that deliberately carry no rule are listed in `quiet`. `tokens` is
// false for a layout-only sheet that reads no theme token by design (TwoPane).
void check_classes(const std::string& tsx_file, const std::string& css_file,
                   const std::string& prefix, const std::set<std::string>& quiet,
                   bool tokens = true) {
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
    if (tokens) {
        check(css.find("var(--") != std::string::npos, css_file + " uses theme tokens");
    }
    check(css.find("#") == std::string::npos || css.find("color: #") == std::string::npos,
          css_file + " has no hard-coded colors");
}

const ir::Node* find_slot(const ir::Node& node, std::string_view name) {
    if (node.kind == ir::NodeKind::Slot && node.name == name) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_slot(child, name)) {
            return found;
        }
    }
    return nullptr;
}

// A Slot is a bare leaf with no condition of its own (validate_slot); the presence guard sits on
// an enclosing element such as the pane wrapper `<View>` in `{first && <View>...</View>}`.
bool slot_draws_conditionally(const ir::Node& node, const ir::Node* slot, bool conditional) {
    if (&node == slot) {
        return conditional;
    }
    const bool under = conditional || node.condition != nullptr;
    for (const ir::Node& child : node.children) {
        if (slot_draws_conditionally(child, slot, under)) {
            return true;
        }
    }
    return false;
}

std::string role_of(const ir::Node& node) {
    return literal_prop(node, "role");
}

const ir::Node* find_role(const ir::Node& node, std::string_view role) {
    if (role_of(node) == role) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_role(child, role)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

int main() {
    // Layout: three named regions drawn only when filled, the content area in `main`.
    {
        Project project;
        add_file(project, "Layout.tsx");
        project.add(parse_file("packages/tessera-ui/LayoutPage.tsx", R"(
import { Layout } from "./Layout";
import { useState } from "tessera";
export function LayoutPage() {
  const [nav, setNav] = useState<bool>(true);
  return (
    <Layout
      header={<Text>Title</Text>}
      panel={nav && <Text>Nav</Text>}
      panelEdge="end"
      contentLabel="Content"
    >
      <Text>Body</Text>
    </Layout>
  );
}
)"));
        const auto module = pipeline(project, "LayoutPage");
        const ir::Component* layout = module ? component(*module, "Layout") : nullptr;
        check(layout != nullptr, "Layout lowers");
        if (layout != nullptr) {
            for (const char* name : {"header", "panel", "footer"}) {
                check(find_slot(layout->root, name) != nullptr,
                      std::string("Layout places the ") + name + " slot");
            }
            for (const char* role : {"banner", "complementary", "main", "contentinfo"}) {
                const ir::Node* region = find_role(layout->root, role);
                check(region != nullptr, std::string("Layout has the ") + role + " landmark");
                check(region == nullptr || std::string(role) == "main" ||
                          region->condition != nullptr,
                      std::string("the ") + role + " region draws only when filled (FR4)");
            }
        }
        check_classes("Layout.tsx", "page-layout.css", "tlay", {});
    }
    // BottomSheetSwitcher: one modal Overlay; the panels are one indexed Slot inside it.
    {
        Project project;
        add_file(project, "BottomSheetSwitcher.tsx");
        project.add(parse_file("packages/tessera-ui/SwitcherPage.tsx", R"(
import { BottomSheetSwitcher } from "./BottomSheetSwitcher";
import { useState } from "tessera";
export function SwitcherPage() {
  const [open, setOpen] = useState<bool>(false);
  const [step, setStep] = useState<int>(1);
  return (
    <BottomSheetSwitcher
      open={open}
      label="Checkout"
      active={step}
      onClose={() => setOpen(false)}
      panels={[<Text>Pick</Text>, <Text>Confirm</Text>]}
    />
  );
}
)"));
        const auto module = pipeline(project, "SwitcherPage");
        const ir::Component* sheet = module ? component(*module, "BottomSheetSwitcher") : nullptr;
        check(sheet != nullptr, "BottomSheetSwitcher lowers");
        if (sheet != nullptr) {
            const ir::Node* overlay = find_kind(sheet->root, ir::NodeKind::Overlay);
            check(overlay != nullptr && literal_prop(*overlay, "layer") == "modal",
                  "the switcher is one modal Overlay (FR1)");
            const ir::Node* panels = find_slot(sheet->root, "panels");
            check(panels != nullptr && panels->slot_index != nullptr,
                  "the panels are one indexed Slot (FR2)");
            // ORD1 (issue #1610, ADR-134): the index clamps with the caller's entry count.
            const ir::Expr* index = panels != nullptr ? panels->slot_index.get() : nullptr;
            const ir::Expr* test = index != nullptr && index->kind == ir::ExprKind::Conditional
                                       ? index->operands[0].get()
                                       : nullptr;
            const ir::Expr* above = test != nullptr && test->operands.size() == 2
                                        ? test->operands[1]->operands[1].get()
                                        : nullptr;
            check(above != nullptr && above->kind == ir::ExprKind::Call && above->id == "length" &&
                      above->operands.size() == 1 && above->operands[0]->id == "prop::panels",
                  "an active past panels.length shows the first panel (ORD1)");
        }
        const ir::Component* page = module ? component(*module, "SwitcherPage") : nullptr;
        if (page != nullptr) {
            std::size_t entries = 0;
            for (const ir::Node& child : page->root.children) {
                entries += child.slot == "panels" ? 1 : 0;
            }
            check(entries == 2, "the caller's array is two entries");
        }
        check_classes("BottomSheetSwitcher.tsx", "bottomsheet-switcher.css", "tbsw", {});
    }
    // TwoPane: two named pane slots, each drawn only when filled; no children slot.
    {
        Project project;
        add_file(project, "TwoPane.tsx");
        project.add(parse_file("packages/tessera-ui/TwoPanePage.tsx", R"(
import { TwoPane } from "./TwoPane";
export function TwoPanePage() {
  return (
    <TwoPane first={<Text>List</Text>} second={<Text>Detail</Text>} />
  );
}
)"));
        const auto module = pipeline(project, "TwoPanePage");
        const ir::Component* two = module ? component(*module, "TwoPane") : nullptr;
        check(two != nullptr, "TwoPane lowers");
        if (two != nullptr) {
            for (const char* name : {"first", "second"}) {
                const ir::Node* slot = find_slot(two->root, name);
                check(slot != nullptr && slot_draws_conditionally(two->root, slot, false),
                      std::string("TwoPane places the ") + name + " slot conditionally");
            }
            check(find_slot(two->root, "") == nullptr,
                  "TwoPane has no children slot, only the two panes");
        }
        check_classes("TwoPane.tsx", "two-pane.css", "ttwo", {}, false);
    }
    // DropdownMenu and MoreMenu render one Menu and forward their children into its slot.
    {
        Project project;
        for (const char* file : {"Menu.tsx", "MenuItem.tsx", "DropdownMenu.tsx", "MoreMenu.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/ForwardPage.tsx", R"(
import { DropdownMenu } from "./DropdownMenu";
import { MoreMenu } from "./MoreMenu";
import { MenuItem } from "./MenuItem";
import { useState } from "tessera";
export function ForwardPage() {
  const [n, setN] = useState<int>(0);
  return (
    <View>
      <DropdownMenu label="Actions">
        <MenuItem label="Open" onSelect={() => setN(1)} />
      </DropdownMenu>
      <MoreMenu>
        {n > 0 && <MenuItem label="Undo" onSelect={() => setN(0)} />}
      </MoreMenu>
    </View>
  );
}
)"));
        const auto module = pipeline(project, "ForwardPage");
        for (const char* name : {"DropdownMenu", "MoreMenu"}) {
            const ir::Component* alias = module ? component(*module, name) : nullptr;
            check(alias != nullptr && alias->root.kind == ir::NodeKind::Component &&
                      alias->root.component == "comp::Menu",
                  std::string(name) + " is one Menu instance");
            check(alias != nullptr && find_slot(alias->root, "") != nullptr &&
                      find_kind(alias->root, ir::NodeKind::Overlay) == nullptr,
                  std::string(name) + " forwards its children and has no markup of its own");
        }
    }
    return finish("library slots tests");
}
