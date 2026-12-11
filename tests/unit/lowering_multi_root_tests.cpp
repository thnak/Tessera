// SPDX-License-Identifier: MIT

// ADR-132: a component that returns a fragment lowers to a `Fragment` root whose children are its
// roots (elements, conditionals, a list, instances), with `node::` ids in pre-order after the
// Fragment; the JSON names the kind; and the forms jsx-subset-v1 section 10.1 still refuses (an empty
// fragment, `{children}` as a root, a fragment as a conditional branch) report
// TESSERA_IR_UNSUPPORTED.

#include "lowering_module_test_util.hpp"
#include "multi_root_fixture.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace lowering_module_test;
namespace ids = tessera::compiler::ids;

lowering::ModuleLoweringResult lower_all() {
    Project project;
    project.add(parse_file("ui/Pair.tsx", multi_root_fixture::kPair));
    project.add(parse_file("ui/Lines.tsx", multi_root_fixture::kLines));
    project.add(parse_file("ui/Nest.tsx", multi_root_fixture::kNest));
    project.add(parse_file("ui/Box.tsx", multi_root_fixture::kBox));
    project.add(parse_file("ui/Host.tsx", multi_root_fixture::kHost));
    return project.lower("multi_root");
}

void test_fragment_roots() {
    auto result = lower_all();
    check(result.has_value(), "the fixture lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* pair = find_component(*result, "Pair");
    const ir::Component* lines = find_component(*result, "Lines");
    const ir::Component* nest = find_component(*result, "Nest");
    const ir::Component* box = find_component(*result, "Box");
    check(pair != nullptr && lines != nullptr && nest != nullptr && box != nullptr,
          "every component lowers");
    if (pair == nullptr || lines == nullptr || nest == nullptr || box == nullptr) {
        return;
    }
    check(pair->root.kind == ir::NodeKind::Fragment && pair->root.id == "node::1",
          "a returned fragment is a Fragment root, first in pre-order");
    check(pair->root.children.size() == 2 && pair->root.children[0].id == "node::2" &&
              pair->root.children[1].id == "node::3" &&
              pair->root.children[0].kind == ir::NodeKind::Text,
          "its roots follow in pre-order");
    check(pair->root.props.empty() && pair->root.style.empty() && !pair->root.condition,
          "the Fragment carries nothing of its own");
    check(lines->root.children.size() == 4 && lines->root.children[0].condition &&
              !lines->root.children[1].condition && lines->root.children[2].condition &&
              lines->root.children[3].loop.has_value(),
          "conditional and list roots keep their condition and loop");
    check(nest->root.children.size() == 3 &&
              nest->root.children[1].kind == ir::NodeKind::Component &&
              nest->root.children[1].component == "comp::Lines",
          "a multi-root instance is an ordinary Component root");
    check(box->root.kind == ir::NodeKind::View, "a one-root component is unchanged");
    check(describe_component(*pair).find("\"kind\": \"Fragment\"") != std::string::npos,
          "the IR JSON names the Fragment kind: " + describe_component(*pair));

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "multi-root-lowering").has_value(), "identity assigns");
    check(!module.components.empty() && !module.components.front().root.ui_id.empty(),
          "the Fragment root gets a uiId like any node");
    check(ir::validate(module).empty(), "the lowered module validates");
}

std::string rejected(std::string_view body, std::string_view props = "") {
    std::string text = "import { Children } from \"tessera\";\n"
                       "type P = { on?: boolean; children: Children" +
                       std::string(props) +
                       " };\n"
                       "export function Odd({ on = false, children }: P) {\n"
                       "  return " +
                       std::string(body) + ";\n}\n";
    Project project;
    project.add(parse_file("ui/Odd.tsx", std::move(text)));
    const auto result = project.lower("odd");
    check(!result.has_value(), "the fragment form is rejected: " + std::string(body));
    return result ? std::string() : first_code(result) + ": " + first_message(result);
}

void test_rejected_forms() {
    const std::string empty = rejected("<></>");
    check(empty.starts_with("TESSERA_IR_UNSUPPORTED") && empty.find("at least one root") !=
                                                             std::string::npos,
          "an empty fragment has no root: " + empty);
    const std::string slot = rejected("<><Text>a</Text>{children}</>");
    check(slot.starts_with("TESSERA_IR_UNSUPPORTED") && slot.find("Slot") != std::string::npos,
          "`{children}` is not a root: " + slot);
    const std::string branch = rejected("<View>{on && <><Text>a</Text></>}</View>");
    check(branch.starts_with("TESSERA_IR_UNSUPPORTED") && branch.find("fragment") != std::string::npos,
          "a fragment is still not a conditional branch: " + branch);
}

} // namespace

int main() {
    test_fragment_roots();
    test_rejected_forms();
    return finish("lowering multi-root tests");
}
