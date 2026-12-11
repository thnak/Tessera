// SPDX-License-Identifier: MIT

// `packages/tessera-ui/PinInput.tsx` together with a demo page, under TestApp goldens: the
// demo instantiates `<PinInput>` seeded, numeric and disabled, and counts the callbacks, so the
// runtime test can drive real keyboard input, a clipboard paste and `EditText` commits through
// the generated base. `--write` regenerates the committed goldens (the Button pattern).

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
#include <vector>

#ifndef TESSERA_CODEGEN_GOLDEN_DIR
#error "TESSERA_CODEGEN_GOLDEN_DIR must be defined by the build"
#endif
#ifndef TESSERA_PININPUT_TSX
#error "TESSERA_PININPUT_TSX must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

bool write_goldens = false;

const ir::Component* find_component(const std::vector<ir::Component>& components,
                                    std::string_view name) {
    for (const ir::Component& component : components) {
        if (component.name == name) {
            return &component;
        }
    }
    return nullptr;
}

constexpr const char* kDemo = "import { useState } from \"tessera\";\n"
                              "import { PinInput } from \"./PinInput\";\n"
                              "export function PinDemo() {\n"
                              "  const [changes, setChanges] = useState<int>(0);\n"
                              "  const [completes, setCompletes] = useState<int>(0);\n"
                              "  return (\n"
                              "    <View>\n"
                              "      <PinInput label=\"Seeded\" defaultValue=\"4821\" length={4}\n"
                              "        onChange={() => setChanges(changes + 1)}\n"
                              "        onComplete={() => setCompletes(completes + 1)} />\n"
                              "      <PinInput label=\"Numeric\" numeric={true}\n"
                              "        onChange={() => setChanges(changes + 10)}\n"
                              "        onComplete={() => setCompletes(completes + 10)} />\n"
                              "      <PinInput label=\"Locked\" disabled={true}\n"
                              "        onChange={() => setChanges(changes + 100)} />\n"
                              "      <Text automationId=\"9001\">{changes}</Text>\n"
                              "      <Text automationId=\"9002\">{completes}</Text>\n"
                              "    </View>\n"
                              "  );\n"
                              "}\n";

void check_goldens(const std::vector<codegen::GeneratedFile>& files) {
    for (const codegen::GeneratedFile& file : files) {
        const std::filesystem::path path =
            std::filesystem::path(TESSERA_CODEGEN_GOLDEN_DIR) / "pininput" / file.path;
        if (write_goldens) {
            std::filesystem::create_directories(path.parent_path());
            std::ofstream out(path, std::ios::binary);
            out << file.text;
            continue;
        }
        std::ifstream golden(path, std::ios::binary);
        std::ostringstream text;
        text << golden.rdbuf();
        check(text.str() == file.text, "the golden " + file.path + " is current");
    }
}

} // namespace

int main(int argc, char** argv) {
    write_goldens = argc > 1 && std::string_view(argv[1]) == "--write";
    std::ifstream in(TESSERA_PININPUT_TSX, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    check(!text.empty(), "PinInput.tsx is readable");
    Project project;
    project.add(parse_file("ui/PinInput.tsx", text));
    project.add(parse_file("ui/PinDemo.tsx", kDemo));
    auto result = project.lower("pininput_demo");
    check(result.has_value(), "the demo project lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library pininput lowering");
    }
    const ir::Component* pin = find_component(result->components, "PinInput");
    check(pin != nullptr, "the PinInput component exists");
    const ir::Component* demo = find_component(result->components, "PinDemo");
    check(demo != nullptr, "the demo component exists");
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "pininput-demo").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the demo module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const auto generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(), "the demo generates C++");
    if (generated) {
        check_goldens(*generated);
    }
    return jsx_test::finish("library pininput lowering");
}
