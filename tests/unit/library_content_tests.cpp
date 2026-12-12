// SPDX-License-Identifier: MIT

// `AvatarGroup`, `Blockquote`, `Citation`, `CodeBlock`, `Thumbnail`, `Timer` and `Timestamp`
// (packages/tessera-ui, docs/specs/components/*.md, the content family of the component catalogue)
// lower as one project, get identity, validate and generate C++. This is the compile-time half of
// their verification; the behavior half is the headless expectations in
// packages/tessera-ui/_registration/Content.txt.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#ifndef TESSERA_LIBRARY_DIR
#error "TESSERA_LIBRARY_DIR must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

std::string read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void add_library(Project& project, const std::string& relative) {
    std::string text = read(std::string(TESSERA_LIBRARY_DIR) + "/" + relative);
    check(!text.empty(), relative + " is readable");
    // Expanded as the driver does: Timer and Timestamp tick through the `useNow` sugar (#1611).
    project.add(parse_file_expanded("packages/tessera-ui/" + relative, std::move(text)));
}

bool has_prop(const ir::Component& component, const std::string& name, const std::string& type) {
    for (const ir::Prop& prop : component.props) {
        if (prop.name == name && prop.type == type) {
            return true;
        }
    }
    return false;
}

} // namespace

int main() {
    Project project;
    for (const char* file : {"Icon.tsx", "icons/IconGlyph.tsx", "Skeleton.tsx", "CopyButton.tsx",
                             "Tooltip.tsx", "HoverCard.tsx", "AvatarGroup.tsx", "Blockquote.tsx",
                             "Citation.tsx",
                             "CodeBlock.tsx", "Thumbnail.tsx", "Timer.tsx", "Timestamp.tsx"}) {
        add_library(project, file);
    }
    // #1300: a Thumbnail fed a network URL (no child), the call site the platform piece unblocked.
    project.add(parse_file("app/ThumbDemo.tsx",
                           "import { Thumbnail } from \"../packages/tessera-ui/Thumbnail\";\n"
                           "export function ThumbDemo() {\n"
                           "  return <Thumbnail label=\"Cover\" src=\"https://img.example/c.png\" "
                           "onError={() => {}} />;\n"
                           "}\n"));
    auto result = project.lower("content");
    check(result.has_value(), "the components lower: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library content");
    }
    for (const char* name : {"AvatarGroup", "Blockquote", "Citation", "CodeBlock", "Thumbnail",
                             "Timer", "Timestamp"}) {
        check(find_component(*result, name) != nullptr,
              std::string("component ") + name + " exists");
    }
    if (const ir::Component* group = find_component(*result, "AvatarGroup")) {
        check(has_prop(*group, "overflow", "int"), "AvatarGroup overflow is an int");
    }
    if (const ir::Component* block = find_component(*result, "CodeBlock")) {
        check(has_prop(*block, "lines", "list<string>"), "CodeBlock lines is a string list");
        check(has_prop(*block, "highlightFrom", "int"), "CodeBlock highlightFrom is an int");
    }
    if (const ir::Component* timer = find_component(*result, "Timer")) {
        check(has_prop(*timer, "elapsed", "int"), "Timer elapsed is an int");
        check(has_prop(*timer, "startedAt", "float"), "Timer startedAt is clock milliseconds");
        check(timer->services.size() == 1 && timer->services[0].registry_id == "tessera.timers",
              "Timer ticks through the TimerHost (useNow)");
    }
    if (const ir::Component* stamp = find_component(*result, "Timestamp")) {
        check(has_prop(*stamp, "date", "int"), "Timestamp date is an int key");
        check(has_prop(*stamp, "relative", "bool"), "Timestamp has the relative switch");
        check(has_prop(*stamp, "utcOffset", "int"), "Timestamp utcOffset is minutes");
        check(has_prop(*stamp, "months", "list<string>"), "Timestamp months is a string list");
    }
    if (const ir::Component* thumb = find_component(*result, "Thumbnail")) {
        check(has_prop(*thumb, "src", "string"), "Thumbnail src is a string (#1300)");
    }
    if (const ir::Component* cite = find_component(*result, "Citation")) {
        check(has_prop(*cite, "number", "int"), "Citation number is an int");
    }

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    module.stylesheets = std::move(result->stylesheets);
    module.types = std::move(result->types);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(),
          "the module generates C++: " + (generated ? std::string() : generated.error().front()));
    if (generated) {
        bool applies_src = false;
        for (const codegen::GeneratedFile& file : *generated) {
            applies_src = applies_src || file.text.find("tessera::ui::paint::apply_image_src(") !=
                                             std::string::npos;
        }
        check(applies_src, "the Thumbnail picture applies its runtime src (#1300)");
    }
    return jsx_test::finish("library content");
}
