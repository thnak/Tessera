// SPDX-License-Identifier: MIT

// ADR-121 (#1563): the per-reason matrix for `TESSERA_LAZY_INELIGIBLE`. A `lazy` instance (or a
// `lazy` bare element branch) that cannot be built on its first show is a named diagnostic with
// the reason, never a silent eager build; the same shapes without `lazy` stay eager and silent.
// Split from codegen_instances_tests.cpp at the file-size limit; the eligible/eager/idle shapes
// and the goldens stay there.

#include "codegen_instances_fixture.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

codegen::CodegenResult generate(const ir::IrModule& module) {
    return codegen::generate(module, {}, std::nullopt);
}

ir::Node* find_conditional_instance(ir::Node& node) {
    if (node.kind == ir::NodeKind::Component && node.condition && !node.loop) {
        return &node;
    }
    for (ir::Node& child : node.children) {
        if (ir::Node* found = find_conditional_instance(child)) {
            return found;
        }
    }
    return nullptr;
}

// ADR-121 (#1563): every ineligibility reason the lazy-branch pass computes must reach a `lazy`
// instance as TESSERA_LAZY_INELIGIBLE with that reason, never a silent eager build. Pinned here
// per shape: a bare element branch (not a Component node), a lazy instance repeated by a list, a
// form-role callee, a context/environment read, a size observation and a behavior. The same shapes
// without `lazy` stay eager and silent (the ADR-087 rule), and `mount="eager"` opts out.
void test_lazy_ineligible_reasons() {
    const auto lazy_instance = [](ir::IrModule& module) {
        for (ir::Component& component : module.components) {
            if (ir::Node* node = find_conditional_instance(component.root)) {
                node->lazy = true;
            }
        }
    };
    const auto expect_reason = [](const codegen::CodegenResult& result, std::string_view reason,
                                  std::string_view what) {
        check(!result.has_value(), std::string(what) + " is rejected");
        if (!result.has_value()) {
            const std::string& message = result.error().front();
            check(contains(message, "TESSERA_LAZY_INELIGIBLE") && contains(message, reason),
                  std::string(what) + ": the diagnostic names the code and the reason (" +
                      std::string(reason) + ")");
        }
    };

    { // A bare element branch: the conditional child is a View, so there is no instance to
      // defer; `lazy` on it (a route element that is an element, not a component) is ineligible.
        ir::IrModule module = instances_fixture::make_instances_module();
        ir::Node& page_root = module.components[0].root;
        page_root.children.push_back(
            instances_fixture::node_of(ir::NodeKind::View, "node::8", "2108", 280));
        ir::Node& branch = page_root.children.back();
        branch.condition = instances_fixture::ref("state::show");
        // A `lazy` element branch carries the mark on the node itself.
        branch.lazy = true;
        expect_reason(generate(module), "bare element branch", "a lazy bare element branch");
        branch.lazy = false;
        check(generate(module).has_value(), "the same bare branch without lazy stays eager");
    }
    { // A lazy instance repeated by a list: the list item owns its instances.
        ir::IrModule module = instances_fixture::make_instances_module();
        ir::Node* repeated = nullptr;
        for (ir::Component& component : module.components) {
            if (ir::Node* node = find_conditional_instance(component.root)) {
                node->lazy = true;
                node->loop =
                    ir::Loop{"entry", std::string(), instances_fixture::ref("state::entries")};
                node->key = instances_fixture::ref("entry");
                repeated = node;
            }
        }
        check(repeated != nullptr, "the fixture has a conditional instance to repeat");
        expect_reason(generate(module), "repeated by a list", "a lazy instance in a list");
    }
    { // A form-role callee: a dedicated `Form` component the conditional instance names, so
      // the list instance (which runs before the lazy pass) still resolves to Row.
        ir::IrModule module = instances_fixture::make_instances_module();
        ir::Component form;
        form.id = "comp::Form";
        form.component_id = "9012";
        form.name = "Form";
        form.source = instances_fixture::span(600, 60);
        form.props.push_back({"label", "string", nullptr, false});
        form.props.push_back({"notes", "list<string>", nullptr, false});
        form.state.push_back({"state::count", "count", "int", instances_fixture::number(0)});
        form.root = instances_fixture::node_of(ir::NodeKind::View, "node::1", "1601", 610);
        form.root.children.push_back(
            instances_fixture::text_node("node::2", "1602", 620, instances_fixture::text("form")));
        module.components.push_back(std::move(form));
        for (ir::Component& component : module.components) {
            if (ir::Node* node = find_conditional_instance(component.root)) {
                node->component = "comp::Form";
            }
        }
        lazy_instance(module);
        expect_reason(generate(module), "form role", "a lazy form-role instance");
    }
    { // A context/environment read.
        ir::IrModule module = instances_fixture::make_instances_module();
        ir::Environment env;
        env.id = "env::theme";
        env.name = "theme";
        env.provider = "context:Theme";
        env.type = "string";
        module.components[1].environment.push_back(std::move(env));
        lazy_instance(module);
        expect_reason(generate(module), "reads a context", "a lazy context-reading instance");
    }
    { // A size observation on a dedicated callee the list instance does not name, so the
      // per-item deferral in the collector does not fire first.
        ir::IrModule module = instances_fixture::make_instances_module();
        ir::Component watched;
        watched.id = "comp::Watched";
        watched.component_id = "9011";
        watched.name = "Watched";
        watched.source = instances_fixture::span(500, 60);
        watched.props.push_back({"label", "string", nullptr, false});
        watched.props.push_back({"notes", "list<string>", nullptr, false});
        watched.state.push_back({"state::count", "count", "int", instances_fixture::number(0)});
        watched.root = instances_fixture::node_of(ir::NodeKind::View, "node::1", "1501", 510);
        watched.root.events["onSizeChange"] = "handler::1";
        module.components.push_back(std::move(watched));
        for (ir::Component& component : module.components) {
            if (ir::Node* node = find_conditional_instance(component.root)) {
                node->component = "comp::Watched";
            }
        }
        lazy_instance(module);
        expect_reason(generate(module), "observes its size", "a lazy size-observing instance");
    }
    { // A behavior declared by the callee.
        ir::IrModule module = instances_fixture::make_instances_module();
        ir::Behavior behavior;
        behavior.id = "beh::trap";
        behavior.hook = "useFocusTrap";
        behavior.behavior = "focus_trap";
        module.components[1].behaviors.push_back(std::move(behavior));
        lazy_instance(module);
        expect_reason(generate(module), "behavior", "a lazy behavior instance");
    }
}

} // namespace

int main() {
    test_lazy_ineligible_reasons();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen lazy diagnostic tests passed\n";
    return 0;
}
