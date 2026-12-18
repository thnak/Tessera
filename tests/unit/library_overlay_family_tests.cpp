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
    // Drawer and BottomSheet: modal panels against a window edge, no anchor.
    {
        Project project;
        for (const char* file : {"Drawer.tsx", "BottomSheet.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/EdgePage.tsx", R"(
import { Drawer } from "./Drawer";
import { BottomSheet } from "./BottomSheet";
import { useState } from "tessera";
export function EdgePage() {
  const [drawer, setDrawer] = useState<bool>(true);
  const [sheet, setSheet] = useState<bool>(true);
  return (
    <View>
      <Drawer open={drawer} title="Filters" side="start" size="lg" onClose={() => setDrawer(false)}>
        <Text>Status</Text>
      </Drawer>
      <BottomSheet open={sheet} label="Share" size="half" onClose={() => setSheet(false)}>
        <Text>Copy link</Text>
      </BottomSheet>
    </View>
  );
}
)"));
        const auto module = pipeline(project, "edge");
        if (module) {
            const ir::Component* drawer = component(*module, "Drawer");
            const ir::Node* overlay =
                drawer != nullptr ? find_kind(drawer->root, ir::NodeKind::Overlay) : nullptr;
            check(overlay != nullptr, "the Drawer is one Overlay (ADR-081)");
            if (overlay != nullptr) {
                check(literal_prop(*overlay, "layer") == "modal",
                      "the Drawer is on the modal layer");
                check(overlay->props.count("anchor") == 0, "the Drawer is against the window edge");
                check(overlay->props.count("side") == 1 && literal_prop(*overlay, "side").empty(),
                      "the Drawer side is an expression (ADR-100)");
                for (const char* flag : {"dismissOnEscape", "dismissOnOutside"}) {
                    check(overlay->props.count(flag) == 1 && literal_prop(*overlay, flag).empty(),
                          std::string("the Drawer ") + flag + " is an expression");
                }
                check(overlay->events.count("onDismiss") == 1, "the Drawer reports dismissal");
                check(overlay->children.size() == 1 &&
                          literal_prop(overlay->children.front(), "role") == "region",
                      "the Drawer content is a region");
            }
            const ir::Component* sheet = component(*module, "BottomSheet");
            const ir::Node* sheet_overlay =
                sheet != nullptr ? find_kind(sheet->root, ir::NodeKind::Overlay) : nullptr;
            check(sheet_overlay != nullptr && literal_prop(*sheet_overlay, "layer") == "modal" &&
                      literal_prop(*sheet_overlay, "side") == "bottom" &&
                      sheet_overlay->props.count("anchor") == 0,
                  "the BottomSheet is a modal Overlay against the bottom edge");
            check(sheet != nullptr && !sheet->services.empty() &&
                      sheet->services.front().type == "tessera::appfw::OverlayService",
                  "the BottomSheet requires the OverlayService");
        }
        check_classes("Drawer.tsx", "drawer.css", "tdrw", {});
        check_classes("BottomSheet.tsx", "bottomsheet.css", "tbsh", {});
    }
    // CommandPalette: modal centre, a text input and a filtered listbox of CommandItems.
    {
        Project project;
        for (const char* file : {"CommandPalette.tsx", "CommandItem.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/CommandPage.tsx", R"(
import { CommandPalette } from "./CommandPalette";
import { useState } from "tessera";
export function CommandPage() {
  const [open, setOpen] = useState<bool>(true);
  return (
    <View>
      <CommandPalette open={open} label="Commands" items={["Open file", "Save", "Close tab"]}
                      shortcuts={["Ctrl+O", "Ctrl+S"]} groups={["File", "File", "Tabs"]}
                      disabledItems={[3]}
                      onClose={() => setOpen(false)} onSelect={(i: int) => setOpen(false)} />
    </View>
  );
}
)"));
        const auto module = pipeline(project, "command");
        if (module) {
            const ir::Component* palette = component(*module, "CommandPalette");
            check(palette != nullptr, "the CommandPalette component exists");
            if (palette != nullptr) {
                const ir::Node* overlay = find_kind(palette->root, ir::NodeKind::Overlay);
                check(overlay != nullptr && literal_prop(*overlay, "layer") == "modal" &&
                          literal_prop(*overlay, "side") == "center",
                      "the palette is a centred modal Overlay");
                check(find_kind(palette->root, ir::NodeKind::TextInput) != nullptr,
                      "the query is a text input");
            }
            const ir::Component* item = component(*module, "CommandItem");
            check(item != nullptr && literal_prop(item->root, "role") == "option",
                  "a CommandItem is an option");
            std::string json = ir::write_ir_json(*module);
            json.erase(std::remove(json.begin(), json.end(), ' '), json.end());
            check(json.find("\"callee\":\"includes\"") != std::string::npos &&
                      json.find("\"callee\":\"toLowerCase\"") != std::string::npos,
                  "each row's hidden is an includes over lowercased text");
            // Issue #1610 (ADR-134): `shortcuts[i]` and `groups[i]` are total list reads; the
            // heading compares `groups[i - 1]`, whose read before row 0 is the zero value "".
            check(json.find("\"kind\":\"listIndex\"") != std::string::npos &&
                      json.find("\"prop::shortcuts\"") != std::string::npos &&
                      json.find("\"prop::groups\"") != std::string::npos,
                  "the key hint and the group heading read the parallel lists by position");
        }
        check_classes("CommandPalette.tsx", "commandpalette.css", "tcmd", {});
        check_classes("CommandItem.tsx", "commandpalette.css", "tcmd",
                      {"tcmd-item-enabled", "tcmd-item-shown"});
    }
    // HoverCard: anchored overlay-layer card that never takes focus.
    {
        Project project;
        add_file(project, "HoverCard.tsx");
        project.add(parse_file("packages/tessera-ui/HoverPage.tsx", R"(
import { HoverCard } from "./HoverCard";
import { useState } from "tessera";
export function HoverPage() {
  const [followed, setFollowed] = useState<bool>(false);
  return (
    <View>
      <HoverCard triggerLabel="@tessera" actionLabel="Follow" onAction={() => setFollowed(true)}>
        <Text>Engine notes.</Text>
      </HoverCard>
    </View>
  );
}
)"));
        const auto module = pipeline(project, "hover");
        if (module) {
            const ir::Component* card = component(*module, "HoverCard");
            const ir::Node* overlay =
                card != nullptr ? find_kind(card->root, ir::NodeKind::Overlay) : nullptr;
            check(overlay != nullptr && literal_prop(*overlay, "layer") == "overlay" &&
                      literal_prop(*overlay, "focus") == "none" &&
                      overlay->props.count("anchor") == 1,
                  "the card is an anchored overlay-layer Overlay that takes no focus");
            check(overlay != nullptr && overlay->props.count("side") == 1 &&
                      literal_prop(*overlay, "side").empty(),
                  "the HoverCard side is an expression");
            check(card != nullptr && !card->refs.empty(), "the trigger ref is declared");
            check(card != nullptr && card->behaviors.size() == 1 &&
                      card->behaviors.front().hook == "useMenuAim" &&
                      card->behaviors.front().behavior == "menu_aim" &&
                      card->behaviors.front().targets.size() == 2,
                  "HoverCard bridges the gap with useMenuAim on trigger and card");
            bool leaving_dep = false;
            if (card != nullptr) {
                for (const ir::Effect& effect : card->effects) {
                    for (const std::string& dep : effect.deps) {
                        leaving_dep =
                            leaving_dep || dep.find("beh::aim.leaving") != std::string::npos;
                    }
                }
            }
            check(leaving_dep, "HoverCard's aim effect depends on the leaving output");
        }
        check_classes("HoverCard.tsx", "hovercard.css", "thc", {"thc-closed"});
    }
    // Lightbox: modal centre with step handling in the handlers.
    {
        Project project;
        add_file(project, "Lightbox.tsx");
        project.add(parse_file("packages/tessera-ui/LightboxPage.tsx", R"(
import { Lightbox } from "./Lightbox";
import { useState } from "tessera";
export function LightboxPage() {
  const [open, setOpen] = useState<bool>(true);
  const [n, setN] = useState<int>(1);
  return (
    <View>
      <Lightbox open={open} label="Photos" index={n} count={3} caption="Harbour"
                onClose={() => setOpen(false)} onPrev={() => setN(n - 1)} onNext={() => setN(n + 1)}>
        <Text>Photo</Text>
      </Lightbox>
    </View>
  );
}
)"));
        const auto module = pipeline(project, "lightbox");
        if (module) {
            const ir::Component* box = component(*module, "Lightbox");
            const ir::Node* overlay =
                box != nullptr ? find_kind(box->root, ir::NodeKind::Overlay) : nullptr;
            check(overlay != nullptr && literal_prop(*overlay, "layer") == "modal" &&
                      literal_prop(*overlay, "side") == "center",
                  "the Lightbox is a centred modal Overlay");
            check(overlay != nullptr && overlay->children.size() == 1 &&
                      literal_prop(overlay->children.front(), "role") == "region",
                  "the Lightbox content is a region");
        }
        check_classes("Lightbox.tsx", "lightbox.css", "tlbx", {});
    }
    // DialogHeroHeader: plain content with a heading.
    {
        Project project;
        add_file(project, "DialogHeroHeader.tsx");
        project.add(parse_file("packages/tessera-ui/HeroPage.tsx", R"(
import { DialogHeroHeader } from "./DialogHeroHeader";
export function HeroPage() {
  return (
    <View>
      <DialogHeroHeader title="Welcome" description="Set up your workspace." tone="accent">
        <Text>Art</Text>
      </DialogHeroHeader>
    </View>
  );
}
)"));
        const auto module = pipeline(project, "hero");
        if (module) {
            const ir::Component* hero = component(*module, "DialogHeroHeader");
            check(hero != nullptr, "the DialogHeroHeader component exists");
            check(hero != nullptr && find_kind(hero->root, ir::NodeKind::Overlay) == nullptr,
                  "the hero header is not an overlay");
        }
        check_classes("DialogHeroHeader.tsx", "dialogheroheader.css", "tdhh", {});
    }
    return jsx_test::finish("library overlay family");
}
