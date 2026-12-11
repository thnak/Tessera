// SPDX-License-Identifier: MIT

// The IR rules of multi-root components (ADR-133, docs/specs/ir-v1-multi-root.md section 2): each
// mutation of the lowered `multi_root_fixture.hpp` module breaks one rule and must report exactly
// the listed diagnostics. The unmutated module is valid.

#include "lowering_module_test_util.hpp"
#include "multi_root_fixture.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace lowering_module_test;
namespace ids = tessera::compiler::ids;
bool g_verbose = false;

std::optional<ir::IrModule> fresh() {
    Project project;
    project.add(parse_file("ui/Pair.tsx", multi_root_fixture::kPair));
    project.add(parse_file("ui/Lines.tsx", multi_root_fixture::kLines));
    project.add(parse_file("ui/Nest.tsx", multi_root_fixture::kNest));
    project.add(parse_file("ui/Box.tsx", multi_root_fixture::kBox));
    project.add(parse_file("ui/Host.tsx", multi_root_fixture::kHost));
    auto result = project.lower("multi_root");
    if (!result) {
        check(false, "the fixture lowers: " + first_message(result));
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "multi-root-ir").has_value(), "identity assigns");
    return module;
}

ir::Component& component(ir::IrModule& module, std::string_view name) {
    for (ir::Component& entry : module.components) {
        if (entry.name == name) {
            return entry;
        }
    }
    return module.components.front();
}

// A fresh node of `kind` that borrows the identity shape of `like` (a unique id and uiId).
ir::Node node_like(const ir::Node& like, ir::NodeKind kind, std::string id, std::string ui_id) {
    ir::Node node;
    node.kind = kind;
    node.id = std::move(id);
    node.ui_id = std::move(ui_id);
    node.source = like.source;
    return node;
}

std::string codes(const ir::IrModule& module) {
    std::string out;
    for (const ir::IrDiagnostic& diagnostic : ir::validate(module)) {
        out += diagnostic.code + ";";
        if (g_verbose) {
            tessera::testing::err() << "  " << diagnostic.message << "\n";
        }
    }
    return out;
}

void expect(std::string_view what, const std::function<void(ir::IrModule&)>& mutate,
            std::string_view expected) {
    std::optional<ir::IrModule> module = fresh();
    if (!module) {
        return;
    }
    mutate(*module);
    check_eq(codes(*module), std::string(expected), std::string(what));
}

constexpr std::string_view kMalformed = "TESSERA_IR_MALFORMED;";

void test_rules() {
    expect("the fixture", [](ir::IrModule&) {}, "");
    expect(
        "M1: a Fragment below the root",
        [](auto& m) {
            ir::Node& host = component(m, "Host").root;
            ir::Node fragment = node_like(host, ir::NodeKind::Fragment, "node::900", "9000001");
            fragment.children.push_back(
                node_like(host, ir::NodeKind::View, "node::901", "9000002"));
            host.children.push_back(std::move(fragment));
        },
        kMalformed);
    expect(
        "M2: a Fragment with no root", [](auto& m) { component(m, "Pair").root.children.clear(); },
        kMalformed);
    expect(
        "M3: a key on the Fragment",
        [](auto& m) { component(m, "Pair").root.key = ir::make_literal(std::string("k")); },
        kMalformed);
    expect(
        "M3: a condition on the Fragment",
        [](auto& m) { component(m, "Pair").root.condition = ir::make_literal(true); }, kMalformed);
    expect(
        "M3: an automationId on the Fragment",
        [](auto& m) {
            ir::Node& root = component(m, "Pair").root;
            root.automation_id = root.ui_id;
        },
        kMalformed);
    expect(
        "M4: a Suspense root",
        [](auto& m) {
            ir::Node& root = component(m, "Pair").root;
            root.children.push_back(
                node_like(root, ir::NodeKind::Suspense, "node::902", "9000003"));
            root.children.back().fallback = std::make_unique<ir::Node>(
                node_like(root, ir::NodeKind::View, "node::903", "9000004"));
            root.children.back().children.push_back(
                node_like(root, ir::NodeKind::View, "node::904", "9000005"));
        },
        kMalformed);
    expect(
        "M4: a Slot root",
        [](auto& m) {
            ir::Component& pair = component(m, "Pair");
            pair.props.push_back(ir::Prop{"children", "children", nullptr});
            pair.root.children.push_back(
                node_like(pair.root, ir::NodeKind::Slot, "node::905", "9000006"));
        },
        "TESSERA_IR_SLOT;");
}

} // namespace

int main(int argc, char**) {
    g_verbose = argc > 1;
    test_rules();
    return finish("ir validate multi-root tests");
}
