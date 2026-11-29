// SPDX-License-Identifier: MIT

// #1196: a handler written inside a `.map` list template may read the template's item and index.
// The lowering records the loop names the actions read in `Handler::captures` (only those it reads,
// in loop order), a handler that reads none keeps an empty list, an arrow parameter shadows a loop
// name, and the IR validator rejects a binding whose enclosing template does not declare a capture.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace {

using namespace lowering_module_test;

constexpr std::string_view kSource =
    "import { useState, Children } from \"tessera\";\n"
    "type PProps = { onPick: () => void; onTake?: (v: int) => void; children: Children };\n"
    "export function P({ onPick, onTake, children }: PProps) {\n"
    "  return <View onClick={() => { onPick(); onTake(1); }}>{children}</View>;\n"
    "}\n"
    "export function Host() {\n"
    "  const [names, setNames] = useState<string[]>([\"a\"]);\n"
    "  const [last, setLast] = useState<int>(0);\n"
    "  const [seen, setSeen] = useState<string>(\"\");\n"
    "  return (\n"
    "    <View>\n"
    "      {names.map((name, i) => (\n"
    "        <P key={i} onPick={() => { setLast(i + 1); setSeen(name); }}\n"
    "           onTake={(i: int) => setLast(i)}><Text>{name}</Text></P>\n"
    "      ))}\n"
    "      {names.map((name) => (\n"
    "        <P key={name} onPick={() => setSeen(name)}><Text>{name}</Text></P>\n"
    "      ))}\n"
    "      {names.map((name) => (\n"
    "        <P key={name} onPick={() => setLast(1)}><Text>{name}</Text></P>\n"
    "      ))}\n"
    "    </View>\n"
    "  );\n"
    "}\n";

std::string joined(const std::vector<std::string>& names) {
    std::string out;
    for (const std::string& name : names) {
        out += (out.empty() ? "" : ",") + name;
    }
    return out;
}

void test_captures() {
    std::unique_ptr<FileFixture> keep = parse_file("ui/Host.tsx", std::string(kSource));
    auto result = lowering::lower_module(keep->module_source(), "list_callback");
    check(result.has_value(), "a handler reading the loop names lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* host = find_component(*result, "Host");
    check(host != nullptr && host->handlers.size() == 4, "four handlers lower");
    if (host == nullptr || host->handlers.size() != 4) {
        return;
    }
    check(joined(host->handlers[0].captures) == "name,i",
          "reads of both names capture item then index: " + joined(host->handlers[0].captures));
    check(joined(host->handlers[1].captures).empty(),
          "an arrow parameter named like the index shadows it: " +
              joined(host->handlers[1].captures));
    check(joined(host->handlers[2].captures) == "name",
          "a handler reading only the item captures only it: " +
              joined(host->handlers[2].captures));
    check(host->handlers[3].captures.empty(), "a handler that reads no loop name captures nothing");
}

void test_validation() {
    std::unique_ptr<FileFixture> keep = parse_file("ui/Host.tsx", std::string(kSource));
    auto result = lowering::lower_module(keep->module_source(), "list_callback");
    check(result.has_value(), "lowers");
    if (!result) {
        return;
    }
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    module.types = std::move(result->types);
    check(tessera::compiler::ids::assign_identity(module, "list_callback").has_value(),
          "identity assignment");
    check(ir::validate(module).empty(), "the lowered module validates");
    check(ir::write_ir_json(module).find("\"captures\": [") != std::string::npos,
          "the captures are written to the IR JSON");
    for (ir::Component& component : module.components) {
        if (component.name != "Host") {
            continue;
        }
        // The last handler is bound inside a template that only declares `name`.
        component.handlers[3].captures.push_back("i");
    }
    const auto diagnostics = ir::validate(module);
    bool unresolved = false;
    for (const auto& diagnostic : diagnostics) {
        unresolved = unresolved || diagnostic.code == "TESSERA_IR_UNRESOLVED";
    }
    check(unresolved, "a capture no enclosing template declares is TESSERA_IR_UNRESOLVED");
}

} // namespace

int main() {
    test_captures();
    test_validation();
    return finish("lowering_list_callback");
}
