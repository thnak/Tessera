// SPDX-License-Identifier: MIT

// Per-branch and per-item component instances in codegen (issue #231,
// docs/design/compiler-node-state.md): a conditional instance keeps its instance in the branch
// slot, a keyed list template owns one instance per item in the item record, and a conditional
// inside a template becomes per-item presence state. The fixture is hand-built IR
// (codegen_instances_fixture.hpp); the stored goldens are owned by `--write` and compiled by the
// build as `tessera_codegen_instances_sample`, which the runtime test drives.

#include "codegen_instances_fixture.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_CODEGEN_INSTANCES_GOLDEN_DIR
#error "TESSERA_CODEGEN_INSTANCES_GOLDEN_DIR must be defined by the build"
#endif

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

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    tessera::testing::TextBuilder out;
    out << in.rdbuf();
    return out.str();
}

void write_file(const std::string& path, const std::string& text) {
    std::filesystem::create_directories(std::filesystem::path(path).parent_path());
    std::ofstream out(path, std::ios::binary);
    out << text;
}

// The canonical ADR-040 path (issue #218): one header-only base per component.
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

void test_fixture_is_valid() {
    std::string codes;
    for (const ir::IrDiagnostic& diagnostic :
         ir::validate(instances_fixture::make_instances_module())) {
        codes += diagnostic.code + ":" + diagnostic.message + "; ";
    }
    check(codes.empty(), "the instance fixture is a valid IR module");
    if (!codes.empty()) {
        tessera::testing::err() << "  " << codes << "\n";
    }
}

void test_generated_shape() {
    const auto result = generate(instances_fixture::make_instances_module());
    check(result.has_value(), "the instance fixture generates");
    if (!result) {
        tessera::testing::err() << "  "
                                << (result.error().empty() ? std::string() : result.error().front())
                                << "\n";
        return;
    }
    const std::string page_header = file_text(*result, "Page.g.hpp");
    const std::string page_source = file_text(*result, "Page.g.hpp");
    const std::string row_header = file_text(*result, "Row.g.hpp");
    check(!page_header.empty() && !page_source.empty() && !row_header.empty(),
          "both components generate a header and a source");

    // The keyed item record owns one instance per item (section 3).
    check(contains(page_header, "struct Item_4 {"), "the keyed template gets an item record");
    check(contains(page_header, "std::unique_ptr<Row> child_4;"),
          "the item record owns the per-item instance by pointer (contracts stay addressable)");
    check(contains(page_header, "std::uint64_t child_4_prop_label_hash_ = 0;"),
          "the item record owns the per-item prop guard");
    check(contains(page_header, "bool mounted_ = false;") &&
              contains(page_header, "tessera::ui::UpdateScheduler* scheduler_ = nullptr;"),
          "the owner keeps its lifecycle and scheduler so a late item joins them");
    check(contains(page_header, "Row child_5_;"),
          "a conditional instance stays a caller member (its state outlives the branch)");
    check(contains(page_header, "branch_5_owned_"),
          "the conditional instance has a branch ownership slot");
    check(!contains(page_header, "Row child_4_;"),
          "a per-item instance is not also a caller member");

    // Build: the item builder creates, props, builds, then joins the owner's lifecycle.
    check(contains(page_source, "tessera_out.child_4 = std::make_unique<Row>();"),
          "build_item_4 creates the instance");
    check(contains(page_source, "tessera_out.child_4->prop_label_ = entry;"),
          "the per-item prop is assigned before build()");
    check(contains(page_source, "tessera_out.child_4->build(*node_4);"),
          "the per-item instance builds against its host node");
    check(contains(page_source, "if (this->mounted_) {") &&
              contains(page_source, "tessera_out.child_4->mount();"),
          "an item created after mount starts mounted");
    check(contains(page_source, "tessera_out.child_4->attach_scheduler(*this->scheduler_);"),
          "an item created after attach joins the scheduler");

    // Per-item content pass: guarded props, per-item presence walk, then the text pass.
    check(contains(page_source, "apply_item_children_2(list_2_items_[tessera_slot], n, "
                                "tessera_index);"),
          "a conditional inside an item runs through the per-item walk");
    check(contains(page_source, "list_4_items_[tessera_slot].child_4_prop_label_hash_"),
          "the per-item prop is hash-guarded in the item record");
    check(contains(page_source, "std::move(tessera_old_items[tessera_match]);"),
          "keyed reuse moves the whole record, instances included");
    check(contains(page_source, "tessera_old_items[tessera_slot].child_4->unmount();"),
          "a removed key unmounts the item's instance before its subtree dies");

    // Lifecycle and scheduler propagation reach the live item instances (section 3).
    check(contains(page_source, "tessera_slot.child_4->mount();") ||
              contains(page_source, "tessera_slot.child_4->mount();"),
          "mount() mounts live item instances");
    check(!contains(page_source, "tessera_slot.child_4->update();"),
          "update() never calls a live item instance (ADR-056: a prop write schedules it)");
    check(contains(page_source, "tessera_slot.child_4->detach_scheduler(scheduler);"),
          "detach_scheduler() leaves the live item instances");

    // A conditional instance in the fixed tree: built once, attached by the branch walk.
    check(contains(page_source, "this->child_5_.build(*node_5);"),
          "the conditional instance is built during build()");
    check(contains(page_source, "this->branch_5_owned_ = std::move(node_5);"),
          "the conditional instance host node goes to its branch slot");
    check(contains(page_source, "attach_child_at(parent, position, branch_5_owned_, "
                                "branch_5_node_);"),
          "the branch walk attaches the conditional instance at its source position");

    // Automation identity: the numeric item key is published on the item root.
    check(contains(page_source, "set_item_key("),
          "a numeric item key is published as the automation item key");

    // The callee maps its list-typed prop (form 4).
    check(contains(row_header, "std::vector<std::string> prop_notes_ = {};"),
          "the callee owns a list-typed prop as a generated vector");
    check(contains(file_text(*result, "Row.g.hpp"), "prop_notes_"),
          "the callee maps the list-typed prop");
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

// ADR-087 slice 6: when a conditional instance is built. Default is the first show; `eager` builds
// it with its owner; `idle` adds the owner's idle hook on top of the first-show build.
void test_mount_modes() {
    const auto shape = [](std::string_view mount) {
        ir::IrModule module = instances_fixture::make_instances_module();
        for (ir::Component& component : module.components) {
            if (ir::Node* node = find_conditional_instance(component.root)) {
                node->mount = std::string(mount);
            }
        }
        const auto result = generate(module);
        return result.has_value() ? file_text(*result, "Page.g.hpp") : std::string();
    };
    const std::string lazy = shape("");
    check(contains(lazy, "void build_branch_5();") && contains(lazy, "branch_5_built_"),
          "the default builds the conditional instance on its first show");
    check(!contains(lazy, "idle_build") && !contains(lazy, "update_ticket_.idle"),
          "the default has no idle hook");
    const std::string eager = shape("eager");
    check(!eager.empty() && !contains(eager, "build_branch_5") &&
              contains(eager, "this->child_5_.build(*node_5);"),
          "mount=eager builds the instance in build(), as before");
    const std::string idle = shape("idle");
    check(contains(idle, "void build_branch_5();") && contains(idle, "bool idle_build();") &&
              contains(idle, "update_ticket_.idle = [](void* context) {") &&
              contains(idle, "if (!branch_5_built_) {"),
          "mount=idle also builds the branch from the owner's idle hook");
}

// ADR-121: `lazy` is a commitment to build late. An eligible instance of a lazy component is built
// on its first show; one that cannot be (here: slot children) is a named diagnostic with the
// reason; the same instance without `lazy` stays eager silently, and `mount="eager"` opts out.
void test_lazy_commitment() {
    const auto build = [](bool lazy, std::string_view mount, bool slot_children) {
        ir::IrModule module = instances_fixture::make_instances_module();
        if (slot_children) {
            module.components[1].props.push_back({"children", "children", nullptr, false});
            module.components[1].root.children.push_back(
                instances_fixture::node_of(ir::NodeKind::Slot, "node::9", "1109", 90));
        }
        for (ir::Component& component : module.components) {
            if (ir::Node* node = find_conditional_instance(component.root)) {
                node->lazy = lazy;
                node->mount = std::string(mount);
                if (slot_children) {
                    node->children.push_back(instances_fixture::text_node(
                        "node::9", "2111", 261, instances_fixture::text("hi")));
                }
            }
        }
        return generate(module);
    };
    const auto eligible = build(true, "", false);
    check(eligible.has_value() &&
              contains(file_text(*eligible, "Page.g.hpp"), "void build_branch_5();"),
          "an eligible lazy instance is built on its first show");
    const auto blocked = build(true, "", true);
    check(!blocked.has_value(), "a lazy instance with slot children is rejected");
    if (!blocked.has_value()) {
        const std::string& message = blocked.error().front();
        check(contains(message, "TESSERA_LAZY_INELIGIBLE") && contains(message, "slot children") &&
                  contains(message, "node::5"),
              "the diagnostic names the code, the instance and the reason");
    }
    const auto silent = build(false, "", true);
    check(silent.has_value() &&
              !contains(file_text(*silent, "Page.g.hpp"), "void build_branch_5();"),
          "without lazy the same instance stays eager and silent (ADR-087 rule)");
    check(build(true, "eager", true).has_value(),
          "mount=eager on a lazy instance is the author's explicit choice, not an error");
}

void test_goldens(bool update) {
    const auto result = generate(instances_fixture::make_instances_module());
    check(result.has_value(), "the instance golden sample generates");
    if (!result) {
        return;
    }
    const std::string directory = TESSERA_CODEGEN_INSTANCES_GOLDEN_DIR;
    if (update) {
        std::filesystem::create_directories(directory);
    }
    for (const codegen::GeneratedFile& file : *result) {
        const std::string path = directory + "/" + file.path;
        if (update) {
            write_file(path, file.text);
            continue;
        }
        const std::string golden = read_file(path);
        check(!golden.empty(), "golden " + file.path + " is readable");
        if (golden != file.text) {
            check(false,
                  file.path + " differs from its golden; run `codegen_instances_tests --write`");
        }
    }
    if (update) {
        tessera::testing::out() << "instance goldens written to " << directory << "\n";
    }
}

void test_determinism() {
    const auto first = generate(instances_fixture::make_instances_module());
    const auto second = generate(instances_fixture::make_instances_module());
    check(first.has_value() && second.has_value(), "the instance sample generates twice");
    if (!first || !second) {
        return;
    }
    check(file_text(*first, "Page.g.hpp") == file_text(*second, "Page.g.hpp"),
          "two runs are byte-identical");
}

// The forms this slice lifts are accepted; the forms it does not cover stay loud.
void test_lifted_and_deferred_forms() {
    check(generate(instances_fixture::make_instances_module()).has_value(),
          "a keyed list of instances, a conditional instance and a conditional inside an item all "
          "generate");

    {
        // Slot content of a per-item instance (#1176): built in item mode, handed to the callee.
        ir::IrModule module = instances_fixture::make_instances_module();
        module.components[1].props.push_back({"children", "children", nullptr, false});
        module.components[1].root.children.push_back(
            instances_fixture::node_of(ir::NodeKind::Slot, "node::9", "1109", 90));
        module.components[0].root.children[1].children.push_back(
            instances_fixture::text_node("node::5", "2110", 260, instances_fixture::ref("entry")));
        const auto result = generate(module);
        check(result.has_value(), "slot children of a per-item instance generate");
        if (result) {
            const std::string page_source = file_text(*result, "Page.g.hpp");
            check(contains(page_source, "tessera_out.child_4->build(*node_"),
                  "the per-item instance is built");
            check(contains(page_source, "std::move(slot_4)"),
                  "the item's slot content is handed to the callee's build()");
            check(contains(page_source, "slot_4.push_back(std::move(node_"),
                  "the item's slot child joins the slot vector");
        }
    }
    {
        // #1171 per item: a conditional directly in the slot of a per-item instance. Row's list
        // child is dropped so the Slot has only static siblings.
        ir::IrModule module = instances_fixture::make_instances_module();
        module.components[1].props.push_back({"children", "children", nullptr, false});
        module.components[1].root.children.pop_back();
        module.components[1].root.children.push_back(
            instances_fixture::node_of(ir::NodeKind::Slot, "node::9", "1109", 90));
        ir::Node shown =
            instances_fixture::text_node("node::5", "2110", 260, instances_fixture::ref("entry"));
        shown.condition =
            ir::make_binary("==", instances_fixture::ref("entry"), instances_fixture::text("a"));
        module.components[0].root.children[1].children.push_back(std::move(shown));
        const auto result = generate(module);
        check(result.has_value(), "a conditional slot child of a per-item instance generates");
        if (result) {
            const std::string page_source = file_text(*result, "Page.g.hpp");
            check(contains(page_source, "tessera_out.branch_5_owned = std::move(node_"),
                  "the item's conditional slot child is stored in the item's branch slot");
            check(contains(page_source,
                           "tessera_out.group_parent_4 = tessera_out.child_4->slot_parent();"),
                  "the item's group parent is the callee's Slot parent");
            check(contains(page_source,
                           "const std::size_t slot_start = tessera_out.child_4->slot_index();"),
                  "the item walk starts at the callee's Slot index");
        }
    }
    {
        // The callee's list sibling makes the Slot index dynamic (#1180): the callee records it
        // in its own walk, and a conditional slot child generates.
        ir::IrModule module = instances_fixture::make_instances_module();
        module.components[1].props.push_back({"children", "children", nullptr, false});
        module.components[1].root.children.push_back(
            instances_fixture::node_of(ir::NodeKind::Slot, "node::9", "1109", 90));
        ir::Node shown =
            instances_fixture::text_node("node::5", "2110", 260, instances_fixture::ref("entry"));
        shown.condition =
            ir::make_binary("==", instances_fixture::ref("entry"), instances_fixture::text("a"));
        module.components[0].root.children[1].children.push_back(std::move(shown));
        const auto result = generate(module);
        check(result.has_value(), "a conditional slot child generates beside a list Slot sibling");
    }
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
    {
        // A `useRef` target on a per-item instance cannot name one item's instance: the target is
        // rejected before any code is emitted.
        ir::IrModule module = instances_fixture::make_instances_module();
        module.components[0].refs.push_back({"useRef::row", "row", "node::4", {}});
        const auto result = generate(module);
        check(!result.has_value(), "a per-item instance `useRef` target is deferred");
    }
}

} // namespace

int main(int argc, char** argv) {
    const bool update = argc > 1 && std::string_view(argv[1]) == "--write";
    if (update) {
        test_goldens(true);
        return failures == 0 ? 0 : 1;
    }
    test_fixture_is_valid();
    test_generated_shape();
    test_mount_modes();
    test_lazy_commitment();
    test_goldens(false);
    test_determinism();
    test_lifted_and_deferred_forms();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen instance tests passed\n";
    return 0;
}
