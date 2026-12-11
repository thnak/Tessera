// SPDX-License-Identifier: MIT

// Behavior forwarding through composition (issue #1183): a parent's generated
// `attach_behaviors` / `refresh_behaviors` / `detach_behaviors` / `dispatch_behavior_accelerator`
// reach the behaviors of its child components - static children and per-item (list) children - so
// a library component that uses a hook (the Button's `usePressFeedback`, a `useHotkeys` callback)
// works without its caller knowing. This TU lowers a small project and checks the committed
// goldens that `behavior_forward_runtime_tests` compiles; `--write` regenerates them.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef TESSERA_CODEGEN_GOLDEN_DIR
#error "TESSERA_CODEGEN_GOLDEN_DIR must be defined by the build"
#endif
#ifndef TESSERA_BUTTON_TSX
#error "TESSERA_BUTTON_TSX must be defined by the build"
#endif
#ifndef TESSERA_SPINNER_TSX
#error "TESSERA_SPINNER_TSX must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

bool write_goldens = false;

// A component whose only job is a `useHotkeys` callback: Ctrl+S counts a save.
constexpr const char* kKeys =
    "import { useState, useHotkeys } from \"tessera\";\n"
    "export function Keys() {\n"
    "  const [saved, setSaved] = useState<int>(0);\n"
    "  const keys = useHotkeys({ chords: \"ctrl+s\", onTrigger: () => setSaved(saved + 1) });\n"
    "  return <Text>{`saved ${saved}`}</Text>;\n"
    "}\n";

// A list of library Buttons: one per label, so every Button is a per-item component instance.
constexpr const char* kRows =
    "import { useState } from \"tessera\";\n"
    "import { Button } from \"./Button\";\n"
    "export function Rows() {\n"
    "  const [labels, setLabels] = useState<string[]>([\"a\", \"b\"]);\n"
    "  const [presses, setPresses] = useState<int>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      {labels.map((label) => (\n"
    "        <Button key={label} label={label} onPress={() => setPresses(presses + 1)}>\n"
    "          <Text>{label}</Text>\n"
    "        </Button>\n"
    "      ))}\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// The parent: a static Button, a static hotkey child and the per-item list. It has no behavior of
// its own, which is the case the forwarding exists for.
constexpr const char* kShell =
    "import { useState } from \"tessera\";\n"
    "import { Button } from \"./Button\";\n"
    "import { Keys } from \"./Keys\";\n"
    "import { Rows } from \"./Rows\";\n"
    "export function Shell() {\n"
    "  const [count, setCount] = useState<int>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      <Button label=\"Add\" onPress={() => setCount(count + 1)}><Text>Add</Text></Button>\n"
    "      <Keys />\n"
    "      <Rows />\n"
    "    </View>\n"
    "  );\n"
    "}\n";

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void check_goldens(const std::vector<codegen::GeneratedFile>& files) {
    const std::filesystem::path dir =
        std::filesystem::path(TESSERA_CODEGEN_GOLDEN_DIR) / "behavior_forward";
    for (const codegen::GeneratedFile& file : files) {
        const std::filesystem::path path = dir / file.path;
        if (write_goldens) {
            std::filesystem::create_directories(dir);
            std::ofstream out(path, std::ios::binary);
            out << file.text;
            continue;
        }
        check(read_file(path) == file.text, "the golden " + file.path + " is current");
    }
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

} // namespace

int main(int argc, char** argv) {
    write_goldens = argc > 1 && std::string_view(argv[1]) == "--write";
    const std::string button = read_file(TESSERA_BUTTON_TSX);
    check(!button.empty(), "Button.tsx is readable");
    const std::string spinner = read_file(TESSERA_SPINNER_TSX);
    check(!spinner.empty(), "Spinner.tsx is readable");

    Project project;
    project.add(parse_file("ui/Button.tsx", button));
    project.add(parse_file("ui/Spinner.tsx", spinner));
    project.add(parse_file("ui/Keys.tsx", kKeys));
    project.add(parse_file("ui/Rows.tsx", kRows));
    project.add(parse_file("ui/Shell.tsx", kShell));
    auto result = project.lower("behavior_forward");
    check(result.has_value(), "the project lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("behavior forward");
    }
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "behavior-forward").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const auto generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(), "the project generates C++");
    if (!generated) {
        return jsx_test::finish("behavior forward");
    }
    check_goldens(*generated);

    // The fixture's role is to give the host tests a generated component tree over the library
    // Button; the recursion itself is owned by codegen_nested_behaviors (#1174). Here only the
    // root seam the hosts call is checked.
    for (const codegen::GeneratedFile& file : *generated) {
        if (file.path == "Shell.g.hpp") {
            check(contains(file.text, "void attach_behaviors(tessera::ui::InputRouter& router);") &&
                      contains(file.text, ".attach_behaviors(router);"),
                  "Shell declares the behavior triple and forwards to its children");
            // Issue #1217: the accelerator dispatch recurses too, static and per-item children.
            check(contains(file.text, "bool dispatch_behavior_accelerator(std::uint32_t fired);") &&
                      contains(file.text,
                               "tessera::ui::dispatch_behavior_accelerator_of(child_4_, fired)"),
                  "Shell forwards a fired accelerator to its nested components");
        }
        if (file.path == "Rows.g.hpp") {
            check(
                contains(file.text, "tessera::ui::dispatch_behavior_accelerator_of(*tessera_slot."),
                "Rows forwards a fired accelerator to its per-item components");
        }
    }
    return jsx_test::finish("behavior forward");
}
