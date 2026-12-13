// SPDX-License-Identifier: MIT

// Retained per-item slot lists (issue #1191, docs/design/compiler-node-state.md sections 3/6.1):
// a list directly in the slot of a per-item component instance is retained per outer item --
// the outer item record owns the inner table, rows build in item mode against it, and the
// host's per-item walk calls the retained reconcile at the List entry. Shapes the retained
// table cannot take (derived/windowed sources, lists wrapped in an element, deeper nesting)
// stay rejected by name. Split from codegen_instances_tests.cpp at the file-size limit; the
// runtime half is in codegen_slot_runtime.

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

std::string file_text(const std::vector<codegen::GeneratedFile>& files, std::string_view path) {
    for (const codegen::GeneratedFile& file : files) {
        if (file.path == path) {
            return file.text;
        }
    }
    return {};
}

ir::Node* find_list_instance(ir::Node& node) {
    if (node.kind == ir::NodeKind::Component && node.loop) {
        return &node;
    }
    for (ir::Node& child : node.children) {
        if (ir::Node* found = find_list_instance(child)) {
            return found;
        }
    }
    return nullptr;
}

void test_per_item_slot_lists() {
    {
        // #1191: a list directly in the slot of a per-item instance is retained per outer item:
        // the outer record owns the inner table, rows build in item mode against it, and the
        // host's per-item walk calls the retained reconcile at the List entry.
        ir::IrModule module = instances_fixture::make_instances_module();
        module.components[1].props.push_back({"children", "children", nullptr, false});
        module.components[1].root.children.push_back(
            instances_fixture::node_of(ir::NodeKind::Slot, "node::9", "1109", 90));
        ir::Node inner =
            instances_fixture::text_node("node::5", "2110", 260, instances_fixture::ref("inner"));
        inner.loop = ir::Loop{"inner", std::string(), instances_fixture::ref("state::entries")};
        inner.key = instances_fixture::ref("inner");
        module.components[0].root.children[1].children.push_back(std::move(inner));
        const auto result = generate(module);
        check(result.has_value(), "a list in a per-item instance's slot generates (#1191)");
        if (result) {
            const std::string page_source = file_text(*result, "Page.g.hpp");
            check(contains(page_source, "std::vector<Item_5> slot_list_5_items;"),
                  "the outer item record owns the retained inner table");
            check(contains(page_source, "apply_slot_list_5(tessera_out, parent, position,"),
                  "the slot-host walk calls the retained reconcile at the List entry");
            check(contains(page_source, "tessera_out.slot_list_5_count"),
                  "the retained count advances the walk position");
            check(!contains(page_source, "list_5_items_"),
                  "no component-level table is declared for a retained list");
        }
    }
    {
        // #1191 pin: a list inside an element inside a per-item instance's slot is still a
        // nested template (only a list directly in the slot is retained).
        ir::IrModule module = instances_fixture::make_instances_module();
        module.components[1].props.push_back({"children", "children", nullptr, false});
        module.components[1].root.children.push_back(
            instances_fixture::node_of(ir::NodeKind::Slot, "node::9", "1109", 90));
        ir::Node wrap = instances_fixture::node_of(ir::NodeKind::View, "node::6", "2111", 270);
        ir::Node inner =
            instances_fixture::text_node("node::5", "2110", 260, instances_fixture::ref("inner"));
        inner.loop = ir::Loop{"inner", std::string(), instances_fixture::ref("state::entries")};
        inner.key = instances_fixture::ref("inner");
        wrap.children.push_back(std::move(inner));
        module.components[0].root.children[1].children.push_back(std::move(wrap));
        const auto result = generate(module);
        check(!result.has_value(), "a list wrapped in an element in a per-item slot is deferred");
        if (!result) {
            check(contains(result.error().front(), "nested list template"),
                  "the wrapped-inner-list rejection names the nested template");
        }
    }
    {
        // #1191 pin: a derived-source (`filter`/`slice`) inner list is rejected by name: the
        // retained table has no component-level derived-source cache.
        ir::IrModule module = instances_fixture::make_instances_module();
        module.components[1].props.push_back({"children", "children", nullptr, false});
        module.components[1].root.children.push_back(
            instances_fixture::node_of(ir::NodeKind::Slot, "node::9", "1109", 90));
        ir::Node inner =
            instances_fixture::text_node("node::5", "2110", 260, instances_fixture::ref("inner"));
        ir::ExprPtr filtered = ir::make_list_filter(instances_fixture::ref("state::entries"),
                                                    "inner", instances_fixture::ref("inner"));
        inner.loop = ir::Loop{"inner", std::string(), std::move(filtered)};
        inner.key = instances_fixture::ref("inner");
        module.components[0].root.children[1].children.push_back(std::move(inner));
        const auto result = generate(module);
        check(!result.has_value(), "a derived-source retained list is rejected (#1191)");
        if (!result) {
            check(contains(result.error().front(), "must be a list reference"),
                  "the derived-source rejection names the limitation");
        }
    }
    {
        // #1191 pin: a windowed inner list is rejected by name (no scroll sync to move it).
        ir::IrModule module = instances_fixture::make_instances_module();
        module.components[1].props.push_back({"children", "children", nullptr, false});
        module.components[1].root.children.push_back(
            instances_fixture::node_of(ir::NodeKind::Slot, "node::9", "1109", 90));
        ir::Node inner =
            instances_fixture::text_node("node::5", "2110", 260, instances_fixture::ref("inner"));
        ir::Loop loop{"inner", std::string(), instances_fixture::ref("state::entries"), "on"};
        inner.loop = std::move(loop);
        inner.key = instances_fixture::ref("inner");
        module.components[0].root.children[1].children.push_back(std::move(inner));
        const auto result = generate(module);
        check(!result.has_value(), "a windowed retained list is rejected (#1191)");
        if (!result) {
            check(contains(result.error().front(), "cannot be windowed"),
                  "the windowed rejection names the limitation");
        }
    }
    {
        // A nested list template stays deferred.
        ir::IrModule module = instances_fixture::make_instances_module();
        ir::Node nested = instances_fixture::node_of(ir::NodeKind::View, "node::9", "2109", 260);
        nested.loop = ir::Loop{"inner", std::string(), instances_fixture::ref("state::entries")};
        nested.key = instances_fixture::ref("inner");
        module.components[0].root.children[0].children.push_back(std::move(nested));
        check(!generate(module).has_value(), "a nested list template is deferred");
    }
    {
        // #1220: a component prop named `id` on a per-item instance is that component's prop, not
        // the node's metadata, so the list template accepts a dynamic value for it.
        ir::IrModule module = instances_fixture::make_instances_module();
        module.components[1].props.push_back({"id", "string", nullptr, false});
        ir::Node* rows = find_list_instance(module.components[0].root);
        check(rows != nullptr, "the fixture has a keyed instance template");
        if (rows != nullptr) {
            rows->props.emplace("id", instances_fixture::ref("entry"));
            const auto result = generate(module);
            check(result.has_value(), "a dynamic `id` prop of a per-item instance generates");
            if (result) {
                check(contains(file_text(*result, "Page.g.hpp"), "prop_id_ = entry;"),
                      "the `id` prop is assigned like any other component prop");
            }
        }
    }
}

} // namespace

int main() {
    test_per_item_slot_lists();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen per-item slot list tests passed\n";
    return 0;
}
