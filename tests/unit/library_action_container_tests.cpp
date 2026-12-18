// SPDX-License-Identifier: MIT

// The action and container library components (docs/specs/components/ButtonGroup.md,
// DropdownMenu.md, MoreMenu.md, Carousel.md, ContextMenu.md, ClickableCard.md,
// SelectableCard.md, SelectableCardGroup.md): each lowers as a project, gets identity, validates
// and generates C++ (the Carousel's nav buttons page through the ref's `scrollBy`, issue #1617;
// the ContextMenu opens at `anchorPoint` on a surviving gesture, issue #1327), and the sheets
// style every class the TSX can set with theme tokens.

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

void pipeline(const Project& project, const std::string& name) {
    auto result = project.lower(name);
    check(result.has_value(), name + " lowers: " + first_message(result));
    if (!result) {
        return;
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
          generated ? name + " generates C++"
                    : name + " generates C++: " +
                          (generated.error().empty() ? std::string() : generated.error().front()));
}

// Every class written as a string literal in `tsx_file` with `prefix` must be styled by `css_file`;
// state classes that deliberately carry no rule are listed in `quiet`.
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
    check(!seen.empty(), tsx_file + " sets " + prefix + " classes");
    for (const std::string& name : seen) {
        if (quiet.count(name) != 0 || name.back() == '-') {
            continue;
        }
        check(css.find("." + name) != std::string::npos, css_file + " styles ." + name);
    }
    check(css.find("var(--") != std::string::npos, css_file + " uses theme tokens");
    check(css.find("color: #") == std::string::npos, css_file + " has no hard-coded colors");
}

} // namespace

int main() {
    {
        Project project;
        add_file(project, "Button.tsx");
        add_file(project, "Spinner.tsx");
        add_file(project, "ButtonGroup.tsx");
        project.add(parse_file("packages/tessera-ui/ButtonGroupPage.tsx", R"(
import { ButtonGroup } from "./ButtonGroup";
import { Button } from "./Button";
import { useState } from "tessera";
export function ButtonGroupPage() {
  const [n, setN] = useState<int>(0);
  return (
    <ButtonGroup label="Edit">
      <Button label="Cut" onPress={() => setN(1)}><Text>Cut</Text></Button>
      <Button label="Copy" onPress={() => setN(2)}><Text>Copy</Text></Button>
    </ButtonGroup>
  );
}
)"));
        pipeline(project, "ButtonGroupPage");
        check_classes("ButtonGroup.tsx", "button-group.css", "tbg", {});
    }
    {
        Project project;
        for (const char* file : {"Menu.tsx", "MenuItem.tsx", "MenuGroup.tsx", "MenuSeparator.tsx",
                                 "DropdownMenu.tsx", "MoreMenu.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/ActionMenusPage.tsx", R"(
import { DropdownMenu } from "./DropdownMenu";
import { MoreMenu } from "./MoreMenu";
import { MenuItem } from "./MenuItem";
import { useState } from "tessera";
export function ActionMenusPage() {
  const [n, setN] = useState<int>(0);
  return (
    <View>
      <DropdownMenu label="Actions" triggerLabel="Actions">
        <MenuItem label="Open" onSelect={() => setN(1)} />
      </DropdownMenu>
      <MoreMenu>
        <MenuItem label="Archive" onSelect={() => setN(2)} />
      </MoreMenu>
    </View>
  );
}
)"));
        pipeline(project, "ActionMenusPage");
        check(read(kDir + "/MoreMenu.tsx").find("More actions") != std::string::npos,
              "MoreMenu names its trigger by default");
    }
    {
        Project project;
        add_file(project, "Carousel.tsx");
        add_file(project, "PageControl.tsx");
        add_file(project, "PageControlDot.tsx");
        project.add(parse_file("packages/tessera-ui/CarouselPage.tsx", R"(
import { Carousel } from "./Carousel";
export function CarouselPage() {
  return (
    <Carousel label="Gallery" pageCount={3}>
      <Text>One</Text>
      <Text>Two</Text>
    </Carousel>
  );
}
)"));
        pipeline(project, "CarouselPage");
        check_classes("Carousel.tsx", "carousel.css", "tcar", {});
        const std::string carousel = read(kDir + "/Carousel.tsx");
        check(carousel.find("scrollBy") != std::string::npos,
              "Carousel pages through the ref's scrollBy (issue #1617)");
        check(carousel.find("scrollTo") != std::string::npos,
              "Carousel page dots scroll through the ref's scrollTo");
        check(carousel.find("PageControl") != std::string::npos,
              "Carousel page dots are a PageControl");
    }
    {
        Project project;
        add_file(project, "ContextMenu.tsx");
        add_file(project, "MenuItem.tsx");
        project.add(parse_file("packages/tessera-ui/ContextMenuPage.tsx", R"(
import { ContextMenu } from "./ContextMenu";
import { MenuItem } from "./MenuItem";
import { useState } from "tessera";
export function ContextMenuPage() {
  const [n, setN] = useState<int>(0);
  return (
    <ContextMenu label="File" trigger={<Text>File row</Text>}>
      <MenuItem label="Open" onSelect={() => setN(1)} />
      <MenuItem label="Rename" onSelect={() => setN(2)} />
    </ContextMenu>
  );
}
)"));
        pipeline(project, "ContextMenuPage");
        const std::string context_menu = read(kDir + "/ContextMenu.tsx");
        check(context_menu.find("anchorPoint") != std::string::npos,
              "ContextMenu anchors its popup at the gesture point (issue #1327)");
        check(context_menu.find("preventDefault") != std::string::npos,
              "ContextMenu replaces the default text menu");
    }
    {
        Project project;
        for (const char* file :
             {"ClickableCard.tsx", "SelectableCard.tsx", "SelectableCardGroup.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/CardsPage.tsx", R"(
import { ClickableCard } from "./ClickableCard";
import { SelectableCard } from "./SelectableCard";
import { SelectableCardGroup } from "./SelectableCardGroup";
import { useState } from "tessera";
export function CardsPage() {
  const [plan, setPlan] = useState<int>(1);
  return (
    <View>
      <ClickableCard label="Open project" onPress={() => setPlan(2)}><Text>Project</Text></ClickableCard>
      <SelectableCard label="Add-on"><Text>Add-on</Text></SelectableCard>
      <SelectableCardGroup label="Plan" options={["Free", "Pro"]} value={plan} onChange={(i: int) => setPlan(i)} />
    </View>
  );
}
)"));
        pipeline(project, "CardsPage");
        check_classes("ClickableCard.tsx", "card-action.css", "tcc", {"tcc-idle"});
        check_classes("SelectableCard.tsx", "card-action.css", "tsc", {"tsc-off"});
        check_classes("SelectableCardGroup.tsx", "card-action.css", "tscg",
                      {"tscg-off", "tscg-enabled"});
    }
    return jsx_test::finish("library action container");
}
