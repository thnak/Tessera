// SPDX-License-Identifier: MIT

// An application component or class with a `tessera-ui` name (gap V-38): the application keeps the
// name and is not restyled by the library, and the library keeps its own component under
// `TesseraUi<Name>`.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#ifndef TESSERA_LIBRARY_DIR
#error "TESSERA_LIBRARY_DIR must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;
namespace style = tessera::ui::style;

const std::string kDir = TESSERA_LIBRARY_DIR;

std::string read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void add_library(Project& project, const std::string& name) {
    std::string text = read(kDir + "/" + name);
    check(!text.empty(), name + " is readable");
    project.add(parse_file("packages/tessera-ui/" + name, std::move(text)));
}

constexpr const char* kAppSpinner = R"(
export function Spinner() {
  return <View className="mine"><Text>app</Text></View>;
}
)";

constexpr const char* kPage = R"(
import { Button } from "tessera-ui/Button";
import { Spinner } from "./Spinner";
import { useState } from "tessera";
export function Page() {
  const [n, setN] = useState<int>(0);
  return (
    <View>
      <Spinner />
      <Button label="Go" onPress={() => setN(1)}><Text>Go</Text></Button>
    </View>
  );
}
)";

bool instantiates(const ir::Node& node, std::string_view id) {
    if (node.component == id) {
        return true;
    }
    return std::any_of(node.children.begin(), node.children.end(),
                       [id](const ir::Node& child) { return instantiates(child, id); });
}

std::size_t shadow_warnings(const lowering::LoweredModule& module) {
    return static_cast<std::size_t>(
        std::count_if(module.warnings.begin(), module.warnings.end(), [](const auto& warning) {
            return warning.diagnostic.code == "TESSERA_COMPONENT_SHADOWS_LIBRARY" &&
                   warning.file == "ui/Spinner.tsx";
        }));
}

// `staged` compiles the library's files as project files; else the bundled registry answers.
void test_component_names(bool staged) {
    const std::string label = staged ? "staged" : "bundled";
    Project project;
    if (staged) {
        add_library(project, "Button.tsx");
        add_library(project, "Spinner.tsx");
    }
    project.add(parse_file("ui/Spinner.tsx", kAppSpinner));
    project.add(parse_file("ui/Page.tsx", kPage));
    const std::vector<lowering::PackageRoot> roots{{"tessera-ui", "packages/tessera-ui"}};
    auto result = lowering::lower_project(project.sources(), "Page", roots);
    check(result.has_value(), label + " lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* mine = find_component(*result, "Spinner");
    const ir::Component* theirs = find_component(*result, "TesseraUiSpinner");
    const ir::Component* button = find_component(*result, "Button");
    const ir::Component* page = find_component(*result, "Page");
    check(mine && theirs && button && page, label + ": both spinners compile");
    if (!mine || !theirs || !button || !page) {
        return;
    }
    check(mine->source.file == "ui/Spinner.tsx", label + ": the app keeps the name");
    check(instantiates(page->root, "comp::Spinner"), label + ": the page uses the app's");
    check(!instantiates(page->root, "comp::TesseraUiSpinner"), label + ": and only it");
    check(instantiates(button->root, "comp::TesseraUiSpinner"),
          label + ": the library Button keeps the library Spinner");
    check(!instantiates(button->root, "comp::Spinner"), label + ": not the app's");
    check(shadow_warnings(*result) == 1, label + ": one warning at the app declaration");

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "shadow-test").has_value(), label + ": identity assigns");
    check(ir::validate(module).empty(), label + ": validates");
    check(codegen::generate(module, {}, std::nullopt).has_value(), label + ": generates C++");
}

void test_no_clash() {
    Project project;
    project.add(parse_file("ui/Page.tsx", R"(
import { Button } from "tessera-ui/Button";
export function Page() {
  return <Button label="Go" onPress={() => {}}><Text>Go</Text></Button>;
}
)"));
    auto result = project.lower("Page");
    check(result.has_value(), "no clash lowers: " + first_message(result));
    if (result) {
        check(find_component(*result, "Spinner") != nullptr, "the library keeps its names");
        check(shadow_warnings(*result) == 0, "and nothing is reported");
    }
}

// Every sheet of the library is inside `@layer tessera-ui`, however the app loads it, and no
// selector starts at a class an application is likely to own.
void test_library_sheets() {
    std::vector<std::filesystem::path> sheets;
    for (const auto& entry : std::filesystem::directory_iterator(kDir)) {
        if (entry.path().extension() == ".css") {
            sheets.push_back(entry.path());
        }
    }
    std::ranges::sort(sheets);
    check(sheets.size() > 100, "the library sheets are found");
    std::string library;
    for (const std::filesystem::path& path : sheets) {
        std::string text = read(path.string());
        std::size_t at = 0;
        while (at < text.size()) {
            if (std::isspace(static_cast<unsigned char>(text[at])) != 0) {
                ++at;
            } else if (text.compare(at, 2, "/*") == 0) {
                at = text.find("*/", at + 2) + 2;
            } else {
                break;
            }
        }
        check(text.compare(at, 19, "@layer tessera-ui {") == 0,
              path.filename().string() + " opens @layer tessera-ui");
        library += text + "\n";
    }

    // The app's own rules: a lower specificity than the library's, and nothing for padding.
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        library +
        ".tbtn-app { display: block; } .card { color: #010203; } .field { color: #010203; }");
    const auto compute = [&sheet](const char* classes) {
        style::StyleNode node;
        node.set_tag("View");
        node.set_class_text(classes);
        return sheet.compute(node, nullptr);
    };
    const auto button = compute("tbtn tbtn-app");
    check(button.value_text(style::PropertyId::Display) == "block",
          "an app rule beats a library rule that comes with a higher order");
    for (const char* name : {"card", "field", "title", "content", "actions", "action", "leading",
                             "trailing", "capsule"}) {
        const auto computed = compute(name);
        check(!computed.contains(style::PropertyId::Display) &&
                  !computed.contains(style::PropertyId::PaddingTop) &&
                  !computed.contains(style::PropertyId::MarginBottom),
              std::string("the library does not restyle an app's .") + name);
    }
}

} // namespace

int main() {
    test_component_names(true);
    test_component_names(false);
    test_no_clash();
    test_library_sheets();
    return finish("library_shadowing");
}
