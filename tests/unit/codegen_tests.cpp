// SPDX-License-Identifier: MIT

// Codegen tests on the ADR-040 generated base (docs/design/codegen.md): the shape of the emitted
// `Sample.g.hpp`, byte-identical determinism (twice and on eight threads) and loud rejection of
// unsupported constructs. The golden of the base is owned by codegen_base_tests
// (`codegen_base_tests --write`), so this file never writes a golden.

#include "codegen_sample_module.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace codegen = tessera::compiler::codegen;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void check_eq(const std::string& actual, const std::string& expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
        ++failures;
    }
}

using tessera::test::codegen_sample::make_sample_module;

codegen::CodegenResult generate_base(const ir::IrModule& module) {
    return codegen::generate(module, {}, std::nullopt);
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

void test_fixture_is_valid() {
    const ir::IrModule module = make_sample_module();
    const std::vector<ir::IrDiagnostic> diagnostics = ir::validate(module);
    std::string codes;
    for (const ir::IrDiagnostic& diagnostic : diagnostics) {
        codes += diagnostic.code + ":" + diagnostic.message + "; ";
    }
    check_eq(codes, "", "the codegen fixture is a valid IR module");
}

void test_generated_shape() {
    const auto result = generate_base(make_sample_module());
    check(result.has_value(), "the sample generates");
    if (!result) {
        tessera::testing::err() << "  error: " << result.error().front() << "\n";
        return;
    }
    check(result->size() == 1, "one header-only file per component");
    if (result->size() != 1) {
        return;
    }
    check_eq((*result)[0].path, "Sample.g.hpp", "deterministic generated-base path");
    const std::string& text = (*result)[0].text;
    check(contains(text, "struct SampleBase"), "component base struct");
    check(contains(text, "int state_count_ = 0;"), "state cell");
    check(contains(text, "tessera::ui::Node* ref_box_ = nullptr;"), "ref field");
    check(contains(text, "double anim_opacity_ = 1.0;"), "animated field");
    check(contains(text, "std::string prop_title_ = {};"), "prop field");
    check(contains(text, "void build(tessera::ui::Node& parent);"), "build declaration");
    check(contains(text, "void handler_1(const tessera::ui::ClickEvent& event);"),
          "handler record signature uses the payload record");
    check(contains(text, "void on_click(const tessera::ui::ClickEvent& event)"),
          "event binding thunk signature uses the payload record");
    check(contains(text, "#include \"tessera/ui/scene/event_payloads.hpp\""),
          "generated header includes the payload records");
    check(contains(text, "#include \"tessera/ui/scene/component_lifecycle.hpp\""),
          "generated header includes the lifecycle seam");
    check(contains(text, "tessera::ui::EffectState effect_sync_state_;"),
          "one effect state per useEffect");
    check(contains(text, "void mount();") && contains(text, "void update_effects();") &&
              contains(text, "void unmount();"),
          "lifecycle methods are declared");
    check(contains(text, "void sync()"), "effect binding thunk signature");
    check(contains(text, "namespace demo"), "module namespace");
    check(contains(text, "auto node_1 = std::make_unique<tessera::ui::Node>("), "node creation");
    check(contains(text, "->set_focusable(true);"), "closest existing API use");
    check(contains(text, "event_adapter_2_onClick") && contains(text, "event_adapter_4_onClick"),
          "one adapter per event-bound node");
    check(contains(text, "component->on_click(tessera::ui::click_event(event));"),
          "binding adapter converts the scene event to its payload record");
    check(contains(text, "component->handler_1(tessera::ui::click_event(event));"),
          "handler adapter converts the scene event to its payload record");
    check(contains(text, "->bind_event(tessera::ui::EventType::Click, "),
          "generated binding attaches with the mapped EventType");
    check(contains(text, "parent.add_child(std::move(node_1));"), "root attached to the parent");
    check(contains(text, "->set_element_kind(\"View\");"), "element kind");
    check(contains(text, "meta_1_id_node_ = node_1.get();"), "dynamic id keeps a node pointer");
    check(contains(text, "meta_1_id_node_->set_element_id(meta_1_id_value_);"),
          "dynamic id applies through set_element_id (Dirty::Style)");
    check(contains(text, "meta_1_class_node_->set_class_name(meta_1_class_value_);"),
          "dynamic className applies through set_class_name");
    check(contains(text, "meta_1_role_node_->set_role(meta_1_role_value_);"),
          "dynamic role applies through set_role");
    check(contains(text, "meta_1_aria_aria_label_node_->set_aria(tessera::ui::AriaKey::Label,"),
          "dynamic aria applies through set_aria");
    check(contains(text, "->set_automation_id(1ull);"), "automation id");
    check(contains(text, "this->text_node_3_ = node_3.get();"),
          "interpolated text node pointer is stored");
    check(contains(text, "SampleBase<Self>::apply_state()"),
          "the generated apply_state recomputes interpolation");
    check(contains(text, "std::uint64_t hash_3 = tessera::ui::kEffectHashSeed;"),
          "interpolation hashes the previous value");
    check(contains(text, "text_node_3_->set_paint_data(std::move(paint_3));"),
          "interpolated text is written through PaintData");
    check(contains(text, "SampleBase<Self>::update()"), "the generated update path is emitted");
    check(contains(text, "->set_inline_style_text(\"width\", \"10px\");"),
          "static inline style is emitted as an attribute setter");
    check(contains(text, "meta_1_style_opacity_node_->set_inline_style_text(\"opacity\","),
          "dynamic inline style is applied through apply_state");
    check(contains(text, "events={onClick:bind::on_click}"), "remaining event gap comment");
    check(!contains(text, "[DEVELOPER_LOGIC_START"), "no protected regions in the generated base");
    check(contains(text, "SampleContract"),
          "the developer class contract is checked at compile time");
    check(contains(text, "text_change_adapter_5(void* context, const tessera::ui::TextChangeEvent& "
                         "event)"),
          "onChange uses the typed TextChange adapter");
    check(contains(text, "this->input_5_runtime_.attach(node_5.get());"),
          "controlled field attaches its text input runtime");
    check(contains(text, "tessera::ui::bind_text_change(*node_5, this->input_5_change_binding_);"),
          "onChange binds through TextChangeBinding");
    check(contains(text, "set_state(state_name_, std::string(e.value),"),
          "inline setter copies the payload value");
    check(contains(text, "input_5_editor_.set_text(text_node_5_value_);"),
          "apply_state syncs the controlled editor buffer");
    check(contains(text, "this->ref_box_ = node_2.get();"), "useRef is assigned its target node");
    check(contains(text, "dep_hash_0(const SampleBase<Self>& component)"),
          "effect deps hash helper is generated");
    check(contains(
              text,
              "tessera::ui::effect_needs_run(effect_sync_state_, Thunks<Self>::dep_hash_0(*this))"),
          "effects run through the lifecycle seam");
    check(contains(text, "sync_cleanup();"), "effect cleanup is invoked");
    check(contains(text, "set_state(state_count_, 1,"), "handler setter action");
}

std::string concatenated(const std::vector<codegen::GeneratedFile>& files) {
    std::string out;
    for (const codegen::GeneratedFile& file : files) {
        out += file.path + "\n" + file.text;
    }
    return out;
}

void test_determinism() {
    const auto first = generate_base(make_sample_module());
    const auto second = generate_base(make_sample_module());
    check(first.has_value() && second.has_value(), "the sample generates twice");
    if (first && second) {
        check_eq(concatenated(*first), concatenated(*second), "two runs are byte-identical");
    }

    constexpr std::size_t kThreads = 8;
    std::array<std::string, kThreads> texts;
    std::array<std::thread, kThreads> threads;
    for (std::size_t i = 0; i < kThreads; ++i) {
        threads[i] = std::thread([&texts, i] {
            const auto generated = generate_base(make_sample_module());
            texts[i] = generated ? concatenated(*generated) : "<error>";
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    for (std::size_t i = 1; i < kThreads; ++i) {
        check_eq(texts[i], texts[0], "concurrent codegen agrees with thread 0");
    }
}

std::string first_error(const codegen::CodegenResult& result);

// A dynamic `focusGroup` expression is runtime metadata since #1077 (vertical Tabs forwards its
// orientation prop): apply_state() maps the string to the scene enum, and an unknown value acts as
// "both".
void test_dynamic_focus_group() {
    using tessera::test::codegen_sample::integer;
    using tessera::test::codegen_sample::text;
    ir::IrModule module = make_sample_module();
    module.components[0].root.props.insert_or_assign(
        "focusGroup",
        ir::make_conditional(ir::make_binary("==", ir::make_ref("state::count"), integer(0)),
                             text("horizontal"), text("vertical")));
    const auto result = generate_base(module);
    check(result.has_value(), first_error(result));
    if (!result) {
        return;
    }
    const std::string& generated = (*result)[0].text;
    check(contains(generated, "meta_1_focus_group_node_ = node_1.get();"),
          "dynamic focusGroup keeps a node pointer");
    check(contains(generated, "tessera::ui::Node::FocusGroup::Horizontal);"),
          "the horizontal axis is applied");
    check(contains(generated, "tessera::ui::Node::FocusGroup::Vertical);"),
          "the vertical axis is applied");
    check(contains(generated, "tessera::ui::Node::FocusGroup::Grid);"), "the grid axis is applied");
    check(contains(generated, "tessera::ui::Node::FocusGroup::Both);"),
          "an unknown axis defaults to both");
}

std::string first_error(const codegen::CodegenResult& result) {
    if (result) {
        return {};
    }
    return result.error().empty() ? std::string("<empty>") : result.error().front();
}

void test_parse_or_emits_the_shared_helper() {
    // Issue #803: `parseIntOr`/`parseFloatOr` emit `tessera::ui::parse_number_or`, the same
    // inline rule the evaluator runs, so the generated C++ and the evaluator agree byte for byte.
    ir::IrModule module = make_sample_module();
    std::vector<ir::ExprPtr> args;
    args.push_back(ir::make_ref("prop::title"));
    args.push_back(ir::make_literal(std::int64_t{0}));
    module.components[0].root.children[0].children[0].text =
        ir::make_call("parseIntOr", std::move(args));
    const auto result = generate_base(module);
    check(result.has_value(), first_error(result));
    if (!result) {
        return;
    }
    std::string all;
    for (const codegen::GeneratedFile& file : *result) {
        all += file.text;
    }
    check(all.find("tessera::ui::parse_number_or(") != std::string::npos,
          "the generated text calls the shared strict-parse helper");
    check(all.find("parseIntOr") == std::string::npos,
          "no internal function name leaks into the generated C++");
}

// The React-compatible `e.target.value` spelling of a text-change payload (react-compat.md
// section 2, #1884) reads the same borrowed text as `e.value`.
void test_text_event_target_value() {
    ir::IrModule module = make_sample_module();
    module.components[0].handlers[1].actions[0].value = ir::make_ref("e.target.value");
    const auto result = generate_base(module);
    check(result.has_value(), first_error(result));
    if (!result) {
        tessera::testing::err() << "  error: " << result.error().front() << "\n";
        return;
    }
    check(contains((*result)[0].text, "set_state(state_name_, std::string(e.target_value),"),
          "an inline setter copies e.target.value through target_value");
}

void test_rejections() {
    {
        ir::IrModule module = make_sample_module();
        module.components[0].root.condition = ir::make_literal(true);
        const auto result = generate_base(module);
        check(!result.has_value() && first_error(result).rfind("TESSERA_CODEGEN_", 0) == 0,
              "a conditional node is rejected loudly");
    }
    {
        ir::IrModule module = make_sample_module();
        module.components[0].root.loop = ir::Loop{"item", "index", ir::make_ref("state::rows")};
        const auto result = generate_base(module);
        check(!result.has_value() && first_error(result).rfind("TESSERA_CODEGEN_", 0) == 0,
              "a loop template is rejected loudly");
    }
    {
        ir::IrModule module = make_sample_module();
        module.components[0].root.kind = ir::NodeKind::Component;
        module.components[0].root.component = "comp::Other";
        const auto result = generate_base(module);
        check(!result.has_value(), "a component reference is rejected until composition lands");
    }
    {
        ir::IrModule module = make_sample_module();
        module.components[0].state[0].type = "Row";
        const auto result = generate_base(module);
        check(!result.has_value() && first_error(result).find("Row") != std::string::npos,
              "a record-typed state cell has no C++ type yet");
    }
    {
        ir::IrModule module = make_sample_module();
        module.components[0].root.children[0].children[0].text = ir::make_ref("ref::box");
        const auto result = generate_base(module);
        check(!result.has_value(), "a node reference has no printable text form");
    }
    {
        ir::IrModule module = make_sample_module();
        module.components[0].root.children[0].children[0].text = ir::make_literal(ir::Null{});
        const auto result = generate_base(module);
        check(!result.has_value(), "a null literal has no printable text form");
    }
    {
        ir::IrModule module = make_sample_module();
        ir::Action dotted;
        dotted.kind = ir::ActionKind::Set;
        dotted.target = "state::count";
        dotted.value = ir::make_ref("event.value");
        module.components[0].handlers[0].actions.push_back(std::move(dotted));
        const auto result = generate_base(module);
        check(!result.has_value(), "a record field read needs the type table");
    }
    {
        ir::IrModule module = make_sample_module();
        module.name = "9bad";
        const auto result = generate_base(module);
        check(!result.has_value(), "an invalid module namespace is rejected");
    }
    {
        ir::IrModule module = make_sample_module();
        module.components[0].root.kind = ir::NodeKind::CustomElement;
        module.components[0].root.element = "Waterfall3D";
        module.components[0].root.children.clear();
        module.components[0].root.events.clear();
        const auto result = generate_base(module);
        check(result.has_value(), "a CustomElement node generates");
        if (result) {
            const std::string& text = (*result)[0].text;
            check(contains(text, "set_element_kind(\"CustomElement\")"),
                  "the CustomElement element kind is emitted");
            check(contains(text, "set_custom_element_id(\"Waterfall3D\")"),
                  "the manifest id is stored on the node");
        }
    }
    {
        ir::IrModule module = make_sample_module();
        module.components[0].root.props["className"] = ir::make_ref("ref::box");
        const auto result = generate_base(module);
        check(!result.has_value(), "dynamic metadata with no printable type is rejected");
    }
    {
        ir::IrModule module = make_sample_module();
        module.components[0].root.automation_id = "not-a-number";
        const auto result = generate_base(module);
        check(!result.has_value(), "a non-numeric automationId is rejected");
    }
}

// `onWheel` on an ordinary element (issue #1328): it binds the scene's `Wheel` event and its typed
// payload converts through `wheel_event_info`, whose `delta_x`/`delta_y` the handler reads.
void test_wheel_event_binding() {
    ir::IrModule module;
    module.name = "demo";
    ir::Component component;
    component.id = "comp::Wheeled";
    component.component_id = "1";
    component.name = "Wheeled";
    component.state.push_back({"state::scrolled", "scrolled", "double", ir::make_literal(0.0)});
    ir::Handler handler;
    handler.id = "handler::1";
    handler.params.push_back({"e", "WheelEvent"});
    ir::Action set;
    set.kind = ir::ActionKind::Set;
    set.target = "state::scrolled";
    set.value = ir::make_ref("e.deltaY");
    handler.actions.push_back(std::move(set));
    component.handlers.push_back(std::move(handler));
    ir::Node root;
    root.kind = ir::NodeKind::View;
    root.id = "node::1";
    root.events["onWheel"] = "handler::1";
    component.root = std::move(root);
    module.components.push_back(std::move(component));

    const auto result = generate_base(module);
    check(result.has_value(), "onWheel generates");
    if (!result) {
        tessera::testing::err() << "  error: " << result.error().front() << "\n";
        return;
    }
    const std::string& text = (*result)[0].text;
    check(contains(text, "->bind_event(tessera::ui::EventType::Wheel, "),
          "onWheel binds the scene Wheel event");
    check(contains(text, "tessera::ui::wheel_event_info(event)"),
          "the adapter converts through wheel_event_info");
    check(contains(text, "e.delta_y"), "the handler reads the wheel delta");
}

// `onDoubleClick` binds the synthesized `DoubleClick` event and converts through `click_event`
// (issue #1328).
void test_double_click_event_binding() {
    ir::IrModule module;
    module.name = "demo";
    ir::Component component;
    component.id = "comp::Doubled";
    component.component_id = "1";
    component.name = "Doubled";
    component.state.push_back({"state::x", "x", "double", ir::make_literal(0.0)});
    ir::Handler handler;
    handler.id = "handler::1";
    handler.params.push_back({"e", "ClickEvent"});
    ir::Action set;
    set.kind = ir::ActionKind::Set;
    set.target = "state::x";
    set.value = ir::make_ref("e.x");
    handler.actions.push_back(std::move(set));
    component.handlers.push_back(std::move(handler));
    ir::Node root;
    root.kind = ir::NodeKind::View;
    root.id = "node::1";
    root.events["onDoubleClick"] = "handler::1";
    component.root = std::move(root);
    module.components.push_back(std::move(component));

    const auto result = generate_base(module);
    check(result.has_value(), "onDoubleClick generates");
    if (!result) {
        tessera::testing::err() << "  error: " << result.error().front() << "\n";
        return;
    }
    const std::string& text = (*result)[0].text;
    check(contains(text, "->bind_event(tessera::ui::EventType::DoubleClick, "),
          "onDoubleClick binds the scene DoubleClick event");
    check(contains(text, "tessera::ui::click_event(event)"),
          "the adapter converts through click_event");
}

// `onLongPress` binds the scene `LongPress` event and converts through `long_press_event_info`
// (issue #1328).
void test_long_press_event_binding() {
    ir::IrModule module;
    module.name = "demo";
    ir::Component component;
    component.id = "comp::Held";
    component.component_id = "1";
    component.name = "Held";
    component.state.push_back({"state::held", "held", "double", ir::make_literal(0.0)});
    ir::Handler handler;
    handler.id = "handler::1";
    handler.params.push_back({"e", "LongPressEvent"});
    ir::Action set;
    set.kind = ir::ActionKind::Set;
    set.target = "state::held";
    set.value = ir::make_ref("e.duration");
    handler.actions.push_back(std::move(set));
    component.handlers.push_back(std::move(handler));
    ir::Node root;
    root.kind = ir::NodeKind::View;
    root.id = "node::1";
    root.events["onLongPress"] = "handler::1";
    component.root = std::move(root);
    module.components.push_back(std::move(component));

    const auto result = generate_base(module);
    check(result.has_value(), "onLongPress generates");
    if (!result) {
        tessera::testing::err() << "  error: " << result.error().front() << "\n";
        return;
    }
    const std::string& text = (*result)[0].text;
    check(contains(text, "->bind_event(tessera::ui::EventType::LongPress, "),
          "onLongPress binds the scene LongPress event");
    check(contains(text, "tessera::ui::long_press_event_info(event)"),
          "the adapter converts through long_press_event_info");
    check(contains(text, "e.duration"), "the handler reads the held duration");
}

} // namespace

int main() {
    test_long_press_event_binding();
    test_double_click_event_binding();
    test_fixture_is_valid();
    test_generated_shape();
    test_determinism();
    test_parse_or_emits_the_shared_helper();
    test_text_event_target_value();
    test_dynamic_focus_group();
    test_wheel_event_binding();
    test_rejections();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen tests passed\n";
    return 0;
}
