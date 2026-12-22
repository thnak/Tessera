// SPDX-License-Identifier: MIT
//
// ADR-149 Phase 0 (issue #1893): the data-driven emitter. A fully static View/Text subtree becomes
// one `constexpr` ComponentTemplateNode table and one `instantiate_component()` call when
// `CodegenOptions::data_driven_template` is on; everything the table cannot spell (dynamic text,
// events, dynamic metadata, inline styles, ids and aria attributes) keeps the straight-line
// construction. The default output stays byte-identical, which is the property the committed
// `.g.hpp` goldens rely on.

#include "codegen_sample_module.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/testing/err_stream.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
using tessera::test::codegen_sample::integer;
using tessera::test::codegen_sample::leaf;
using tessera::test::codegen_sample::span;
using tessera::test::codegen_sample::text;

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

codegen::CodegenOptions template_options() {
    codegen::CodegenOptions options;
    options.data_driven_template = true;
    return options;
}

// A static View/Text tree beside one dynamic `Text` and one event-bearing `View`:
//
//   node::1 View
//     node::2 View class="card" role="button" automationId="42"
//       node::3 Text class="card-title" "Hi"     <- static, captured with its parent
//     node::4 View
//       node::5 Text {state::count}              <- dynamic text, cannot be a row
//     node::6 View onClick                      <- an event binding, cannot be a row
ir::IrModule make_module() {
    ir::IrModule module;
    module.name = "demo";

    ir::Component sample;
    sample.id = "comp::Sample";
    sample.component_id = "1";
    sample.name = "Sample";
    sample.source = span(0, 100, 1, 1);
    sample.state.push_back({"state::count", "count", "int", integer(0)});

    ir::Node root = leaf(ir::NodeKind::View, "node::1", "1");

    ir::Node card = leaf(ir::NodeKind::View, "node::2", "2");
    card.props.emplace("className", text("card"));
    card.props.emplace("role", text("button"));
    card.automation_id = "42";
    ir::Node caption = leaf(ir::NodeKind::Text, "node::3", "3");
    caption.props.emplace("className", text("card-title"));
    caption.text = text("Hi");
    card.children.push_back(std::move(caption));
    root.children.push_back(std::move(card));

    ir::Node dynamic_box = leaf(ir::NodeKind::View, "node::4", "4");
    ir::Node dynamic_text = leaf(ir::NodeKind::Text, "node::5", "5");
    dynamic_text.text = ir::make_ref("state::count");
    dynamic_box.children.push_back(std::move(dynamic_text));
    root.children.push_back(std::move(dynamic_box));

    ir::Node clickable = leaf(ir::NodeKind::View, "node::6", "6");
    clickable.events.emplace("onClick", "bind::on_click");
    root.children.push_back(std::move(clickable));

    // An authored automation id of 0 keeps the straight-line path: the row's 0 means "none".
    ir::Node zero_id = leaf(ir::NodeKind::View, "node::7", "7");
    zero_id.automation_id = "0";
    zero_id.props.emplace("className", text("zero"));
    root.children.push_back(std::move(zero_id));

    sample.root = std::move(root);
    module.components.push_back(std::move(sample));

    ir::Binding binding;
    binding.id = "bind::on_click";
    binding.component = "comp::Sample";
    binding.kind = ir::BindingKind::Event;
    binding.source = span(40, 10, 4, 3);
    binding.region = "on_click";
    binding.params.push_back({"event", "ClickEvent"});
    module.bindings.push_back(std::move(binding));
    return module;
}

std::string generated(const codegen::CodegenOptions& options) {
    const auto result = codegen::generate(make_module(), {}, std::nullopt, options);
    if (!result || result->empty()) {
        check(false, "the sample generates");
        return {};
    }
    // The data-driven output is a header and the core's bodies; the checks below read both.
    std::string text;
    for (const codegen::GeneratedFile& file : *result) {
        text += file.text;
    }
    return text;
}

// The default output is what every committed golden was generated from: no table, no call, and the
// straight-line construction of every node.
void test_default_is_unchanged() {
    const std::string text = generated(codegen::CodegenOptions{});
    if (text.empty()) {
        return;
    }
    check(!contains(text, "instantiate_component"), "the default emits no table call");
    check(!contains(text, "tessera_template_"), "the default emits no template table");
    for (const char* node : {"node_2", "node_3", "node_4", "node_5", "node_6", "node_7"}) {
        check(contains(text, "auto " + std::string(node) + " = std::make_unique<tessera::ui::Node"),
              std::string("the default creates ") + node);
    }
}

// The eligible pair becomes one nested table: the card row attaches to the root and the caption to
// the card, so the call passes the pointer array the runtime indexes parents through.
void test_static_pair_is_one_table() {
    const std::string text = generated(template_options());
    if (text.empty()) {
        return;
    }
    check(contains(text, "static constexpr std::array<tessera::ui::ComponentTemplateNode, 2> "
                         "tessera_template_2 = {{"),
          "the static pair emits a two-row table");
    check(contains(text, "{.parent = 0u, .element = tessera::ui::ElementKind::View, .class_list = "
                         "tessera::ui::style::kClassList<\"card\">, .node_id = 2ull, "
                         ".automation_id = 42ull, .role = tessera::ui::AriaRole::Button, "
                         ".has_role = true},"),
          "the card row carries every constant attribute");
    check(contains(text, "{.parent = 1u, .element = tessera::ui::ElementKind::Text, .class_list = "
                         "tessera::ui::style::kClassList<\"card-title\">, .node_id = 3ull, "
                         ".text = \"Hi\"},"),
          "the caption row attaches to row 1 and carries its text");
    check(contains(text, "std::array<tessera::ui::Node*, 2> tessera_nodes_2{};"),
          "a nested table asks the runtime for the created pointers");
    check(contains(text, "tessera::ui::instantiate_component(tessera_template_2, *node_1, "
                         "node_id_base_, tessera_nodes_2.data());"),
          "the table is instantiated under the build parent");
    check(!contains(text, "auto node_2 = std::make_unique"), "the card is no longer built by hand");
    check(!contains(text, "auto node_3 = std::make_unique"), "the caption is no longer built by "
                                                             "hand");
}

// A node the row cannot express keeps the straight-line path: dynamic text, an event binding, and
// the parent of either (its child loop still needs the parent variable).
void test_ineligible_nodes_keep_the_old_path() {
    const std::string text = generated(template_options());
    if (text.empty()) {
        return;
    }
    check(contains(text, "auto node_4 = std::make_unique"), "the dynamic parent is still built");
    check(contains(text, "auto node_5 = std::make_unique"), "a dynamic Text is still built");
    check(contains(text, "this->text_node_5_ = node_5.get();"),
          "the dynamic Text keeps its apply_state pointer");
    check(contains(text, "auto node_6 = std::make_unique"), "an event-bearing node is still built");
    check(contains(text, "node_6->bind_event"), "its event binding is unchanged");
    check(contains(text, "auto node_7 = std::make_unique"),
          "an authored automation id of 0 is still built");
}

// The generated base includes the table type only when the switch is active, so the default output
// keeps its exact include list.
void test_source_include_is_switch_gated() {
    const std::string on = generated(template_options());
    const std::string off = generated(codegen::CodegenOptions{});
    if (on.empty() || off.empty()) {
        return;
    }
    check(contains(on, "#include \"tessera/ui/scene/component_template.hpp\""),
          "the data-driven base includes the table header");
    check(!contains(off, "component_template.hpp"), "the default base keeps its include list");
}

// ADR-149 decision item 2: the bodies are members of a non-template core in `<Name>.g.cpp`, the
// header only declares them, and the CRTP layer adds one slot per binding.
void test_bodies_leave_the_header() {
    const auto on = codegen::generate(make_module(), {}, std::nullopt, template_options());
    const auto off = codegen::generate(make_module(), {}, std::nullopt, codegen::CodegenOptions{});
    if (!on || !off || on->size() != 2 || off->size() != 1) {
        check(false, "the core is two files, the default base one");
        return;
    }
    const std::string& header = (*on)[0].text;
    const std::string& bodies = (*on)[1].text;
    check((*on)[0].path == "Sample.g.hpp" && (*on)[1].path == "Sample.g.cpp", "the file names");
    check(contains(header, "struct SampleBaseCore {"), "the header declares the core");
    check(contains(header, "template <class Self>\n    struct SampleBase : SampleBaseCore {"),
          "the developer class still derives from SampleBase<Self>");
    check(contains(header, "void (*on_click)(SampleBaseCore& core, const "
                           "tessera::ui::ClickEvent& event);"),
          "the binding is a slot");
    check(contains(header, "return tessera_slots_->on_click(*this, event); }"),
          "the core calls the developer through the slot");
    check(contains(header, "TESSERA_CG_MISSING_BINDING"), "the contract stays in the header");
    check(!contains(header, "SampleBaseCore::"), "the header defines no member body");
    check(contains(bodies, "#include \"Sample.g.hpp\""), "the bodies need no developer header");
    check(contains(bodies, "void SampleBaseCore::build(tessera::ui::Node& parent) {"),
          "build() is an ordinary function");
    check(!contains(bodies, "template <class Self>") && !contains(bodies, "<Self>"),
          "no body depends on the developer class");
}

// `#line` mapping: the contract is in the header, so the header carries the TSX position and the
// directive that resumes on its own line; the bodies carry none of the header's markers.
void test_line_map_stays_in_the_header() {
    codegen::CodegenOptions options = template_options();
    options.line_directives = true;
    const auto result = codegen::generate(make_module(), {}, std::nullopt, options);
    if (!result || result->size() != 2) {
        check(false, "the mapped core generates");
        return;
    }
    const std::string& header = (*result)[0].text;
    check(contains(header, "#line 4 \""), "the contract maps to the TSX line of the binding");
    check(contains(header, " \"Sample.g.hpp\"\n"), "the header resumes on its own line");
    for (const codegen::GeneratedFile& file : *result) {
        check(!contains(file.text, "//@tessera-line"), "no marker survives in " + file.path);
    }
}

// A caller of `Chip` with two constant props, a constant list, a callback and one prop that reads
// the caller's state.
ir::IrModule make_caller_module() {
    ir::IrModule module;
    module.name = "demo";
    ir::Component chip;
    chip.id = "comp::Chip";
    chip.component_id = "11";
    chip.name = "Chip";
    chip.source = span(0, 50, 1, 1);
    chip.props.push_back({"label", "string", nullptr});
    chip.props.push_back({"size", "int", nullptr});
    chip.props.push_back({"tags", "list<string>", nullptr});
    chip.props.push_back({"open", "bool", nullptr});
    chip.props.push_back({"onPick", "callback", nullptr});
    chip.root = leaf(ir::NodeKind::View, "node::1", "12");

    ir::Component page;
    page.id = "comp::Page";
    page.component_id = "21";
    page.name = "Page";
    page.source = span(100, 50, 9, 1);
    page.state.push_back({"state::open", "open", "bool", ir::make_literal(false)});
    ir::Handler pick;
    pick.id = "handler::1";
    pick.source = span(110, 10, 10, 1);
    ir::Action action;
    action.kind = ir::ActionKind::Set;
    action.target = "state::open";
    action.value = ir::make_literal(true);
    pick.actions.push_back(std::move(action));
    page.handlers.push_back(std::move(pick));
    page.root = leaf(ir::NodeKind::View, "node::1", "22");
    ir::Node use = leaf(ir::NodeKind::Component, "node::2", "23");
    use.component = "comp::Chip";
    use.props.emplace("label", text("Beta"));
    use.props.emplace("size", integer(3));
    auto tags = std::make_unique<ir::Expr>();
    tags->kind = ir::ExprKind::Array;
    tags->operands.push_back(text("a"));
    tags->operands.push_back(text("b"));
    use.props.emplace("tags", std::move(tags));
    use.props.emplace("open", ir::make_ref("state::open"));
    use.events.emplace("onPick", "handler::1");
    page.root.children.push_back(std::move(use));
    module.components.push_back(std::move(chip));
    module.components.push_back(std::move(page));
    return module;
}

// Constant props and callbacks are one block behind one flag; a prop that reads state keeps its
// gate. The default output keeps a guard and a gate per prop.
void test_constant_props_are_applied_once() {
    const auto on = codegen::generate(make_caller_module(), {}, std::nullopt, template_options());
    const auto off = codegen::generate(make_caller_module(), {}, std::nullopt);
    if (!on || !off || on->size() != 4 || off->size() != 2) {
        check(false, "the caller generates");
        if (!on) {
            tessera::testing::err() << on.error().front() << "\n";
        }
        return;
    }
    const std::string& header = (*on)[2].text;
    const std::string& bodies = (*on)[3].text;
    check(contains(bodies, "if (!constant_props_applied_) {"), "one flag guards the block");
    check(contains(bodies, "tessera::ui::assign_constant(this->child_2_.prop_label_, \"Beta\");"),
          "a constant string goes through the helper");
    check(contains(bodies, "static constexpr std::string_view kProp_2_tags[] = {\"a\", \"b\"};"),
          "a constant list is constexpr data");
    check(contains(bodies, "this->child_2_.prop_size_ = 3;"), "a constant number is a store");
    check(contains(bodies, "this->child_2_.prop_onPick_ = [this]() {"), "the callback is bound");
    check(contains(bodies, "if (dirty_.intersects(kDirty_prop_2_open)) {"),
          "a prop that reads state keeps its gate");
    for (const char* gone : {"kDirty_prop_2_label", "note_dirty(Chip::kBit_prop_label_)"}) {
        check(!contains(bodies, gone), std::string("a constant prop needs no ") + gone);
    }
    check(!contains(header, "_bound_"), "no guard member per constant prop");
    const std::string& base = (*off)[1].text;
    check(contains(base, "child_2_prop_label_bound_") && !contains(base, "constant_props_applied_"),
          "the default output keeps a guard per prop");
}

} // namespace

int main() {
    test_constant_props_are_applied_once();
    test_bodies_leave_the_header();
    test_line_map_stays_in_the_header();
    test_default_is_unchanged();
    test_static_pair_is_one_table();
    test_ineligible_nodes_keep_the_old_path();
    test_source_include_is_switch_gated();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen template tests passed\n";
    return 0;
}
