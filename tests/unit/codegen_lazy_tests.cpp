// SPDX-License-Identifier: MIT

// ADR-121 (#1563): the per-reason matrix for `TESSERA_LAZY_INELIGIBLE`. A `lazy` instance (or a
// `lazy` bare element branch) that cannot be built on its first show is a named diagnostic with
// the reason, never a silent eager build; the same shapes without `lazy` stay eager and silent.
// A direct slot-content branch of a caller is eligible (slot-host lazy branch, ADR-121 decision
// 5) unless its group is a list-item slot (inside a list template). Split from
// codegen_instances_tests.cpp at the file-size limit; the eligible/eager/idle shapes and the
// goldens stay there.

#include "codegen_instances_fixture.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <vector>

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

ir::Node* find_node_by_id(ir::Node& node, std::string_view id) {
    if (node.id == id) {
        return &node;
    }
    for (ir::Node& child : node.children) {
        if (ir::Node* found = find_node_by_id(child, id)) {
            return found;
        }
    }
    return nullptr;
}

ir::Component* find_component_named(ir::IrModule& module, std::string_view name) {
    for (ir::Component& component : module.components) {
        if (component.name == name) {
            return &component;
        }
    }
    return nullptr;
}

std::string generated_file(const codegen::CodegenResult& result, std::string_view path) {
    if (!result) {
        return {};
    }
    for (const codegen::GeneratedFile& file : *result) {
        if (file.path == path) {
            return file.text;
        }
    }
    return {};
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

// ADR-121 decision 5 (#1563): a direct slot-content conditional instance of a caller (a slot-host
// branch) builds on its first show like a fixed conditional instance; the caller's slot walk runs
// the branch builder before attaching the host inside the callee's Slot parent. `mount="idle"`
// pre-builds it and `mount="eager"` is the opt-out. Pinned here on the Shell fixture: `<Frame>`
// takes a conditional `<Row>` directly in its `{children}` slot (node::3).
void test_slot_host_lazy_branch() {
    {
        ir::IrModule module = instances_fixture::make_instances_module();
        ir::Component* shell = find_component_named(module, "Shell");
        ir::Node* row = shell != nullptr ? find_node_by_id(shell->root, "node::3") : nullptr;
        check(row != nullptr, "the fixture has Shell's slot-content conditional instance");
        if (row == nullptr) {
            return;
        }
        row->lazy = true; // the `lazy` commitment is eligible in slot content outside a list item
        const auto generated = generate(module);
        check(generated.has_value(), "a lazy slot-content branch generates: " +
                                         (generated ? std::string() : generated.error().front()));
        const std::string shell_text = generated_file(generated, "Shell.g.hpp");
        check(contains(shell_text, "void build_branch_3();") &&
                  contains(shell_text, "bool branch_3_built_ = false;"),
              "the slot-content branch gets its own branch builder and built flag");
        check(contains(shell_text, "if (!branch_3_built_) { build_branch_3(); }"),
              "the slot-host walk builds the branch on its first show");
        const std::size_t build_at = shell_text.find("inline void ShellBase<Self>::build(");
        const std::size_t branch_at =
            shell_text.find("inline void ShellBase<Self>::build_branch_3()");
        const std::size_t child_build = shell_text.find("this->child_3_.build(*node_3);");
        check(build_at != std::string::npos && branch_at != std::string::npos &&
                  child_build != std::string::npos && build_at < branch_at &&
                  child_build > branch_at,
              "build() does not build the slot-content instance; build_branch_3() does");
        check(contains(shell_text, "this->child_2_.slot_parent()") &&
                  contains(shell_text, "this->children_parent_2_ ="),
              "the caller's walk still anchors at the callee's Slot parent");
    }
    {
        ir::IrModule module = instances_fixture::make_instances_module();
        ir::Component* shell = find_component_named(module, "Shell");
        ir::Node* row = shell != nullptr ? find_node_by_id(shell->root, "node::3") : nullptr;
        if (row != nullptr) {
            row->mount = "idle";
        }
        const auto generated = generate(module);
        const std::string shell_text = generated_file(generated, "Shell.g.hpp");
        check(contains(shell_text, "bool idle_build();") &&
                  contains(shell_text, "update_ticket_.idle = [](void* context) {") &&
                  contains(shell_text, "if (!branch_3_built_) {"),
              "mount=idle on a slot-content branch adds the owner's idle hook");
    }
    {
        ir::IrModule module = instances_fixture::make_instances_module();
        ir::Component* shell = find_component_named(module, "Shell");
        ir::Node* row = shell != nullptr ? find_node_by_id(shell->root, "node::3") : nullptr;
        if (row != nullptr) {
            row->lazy = true;
            row->mount = "eager";
        }
        const auto generated = generate(module);
        const std::string shell_text = generated_file(generated, "Shell.g.hpp");
        check(generated.has_value() && !contains(shell_text, "build_branch_3") &&
                  contains(shell_text, "this->child_3_.build(*node_3);"),
              "mount=eager keeps the slot-content branch eager even on a lazy binding");
    }
}

// The slot-content forms that still cannot build late keep their named reason: a slot host inside
// a list template (the item record owns its branch slots and has no late builder), and an
// ineligible callee (a behavior) inside a non-template slot host. A bare element branch in slot
// content is the same bare-element diagnostic as anywhere else.
void test_slot_content_ineligible_matrix() {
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
    { // A conditional instance directly in the slot of a per-item Frame (a list template): the
      // item record owns the branch slot, so it stays eager and the lazy mark is reported.
        ir::IrModule module = instances_fixture::make_instances_module();
        ir::Component* gate = find_component_named(module, "Gate");
        ir::Node* frame = gate != nullptr ? find_node_by_id(gate->root, "node::5") : nullptr;
        check(frame != nullptr, "the fixture has Gate's per-item Frame slot host");
        if (frame != nullptr) {
            ir::Node row =
                instances_fixture::node_of(ir::NodeKind::Component, "node::9", "1408", 490);
            row.component = "comp::Row";
            row.condition = instances_fixture::ref("state::open");
            row.props.emplace("label", instances_fixture::text("x"));
            std::vector<ir::ExprPtr> none;
            row.props.emplace("notes", ir::make_array(std::move(none)));
            row.lazy = true;
            frame->children.push_back(std::move(row));
            expect_reason(generate(module), "slot content of a list item",
                          "a lazy branch in list-item slot content");
        }
    }
    { // A behavior on the callee of a slot-content branch (a dedicated callee so the fixture's
      // other Row instances are unaffected).
        ir::IrModule module = instances_fixture::make_instances_module();
        ir::Component slot_row = instances_fixture::make_row_component();
        slot_row.id = "comp::SlotRow";
        slot_row.component_id = "9010";
        slot_row.name = "SlotRow";
        ir::Behavior behavior;
        behavior.id = "beh::trap";
        behavior.hook = "useFocusTrap";
        behavior.behavior = "focus_trap";
        slot_row.behaviors.push_back(std::move(behavior));
        module.components.push_back(std::move(slot_row));
        ir::Component* shell = find_component_named(module, "Shell");
        ir::Node* row = shell != nullptr ? find_node_by_id(shell->root, "node::3") : nullptr;
        check(row != nullptr, "the fixture has Shell's slot-content branch");
        if (row != nullptr) {
            row->component = "comp::SlotRow";
            row->lazy = true;
        }
        expect_reason(generate(module), "behavior",
                      "a lazy slot-content branch whose callee has a behavior");
    }
    { // A bare element branch directly in slot content.
        ir::IrModule module = instances_fixture::make_instances_module();
        ir::Component* gate = find_component_named(module, "Gate");
        ir::Node* frame = gate != nullptr ? find_node_by_id(gate->root, "node::2") : nullptr;
        ir::Node* shown = frame != nullptr ? find_node_by_id(*frame, "node::3") : nullptr;
        check(shown != nullptr, "the fixture has Gate's bare conditional slot child");
        if (shown != nullptr) {
            shown->lazy = true;
            expect_reason(generate(module), "bare element branch",
                          "a lazy bare element branch in slot content");
        }
    }
}

} // namespace

int main() {
    test_lazy_ineligible_reasons();
    test_slot_host_lazy_branch();
    test_slot_content_ineligible_matrix();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen lazy diagnostic tests passed\n";
    return 0;
}
