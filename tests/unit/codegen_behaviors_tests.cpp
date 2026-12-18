// SPDX-License-Identifier: MIT
//
// Behavior hook codegen (docs/specs/behavior-hooks-v1.md section 9, issue #641): a component that
// calls a behavior hook gets one `Instance` slot per behavior, a public
// `attach_behaviors(InputRouter&)` / `refresh_behaviors()` / `detach_behaviors()` triple the owner
// calls, and one read accessor per output. A component that calls none generates no behavior
// surface at all, so every existing golden stays byte-identical.
//
// The wiring is what #641 exists for: before it, the generated base owned behavior slots that
// nothing ever attached, so a behavior hook was inert in generated code no matter what the engine
// implemented.

#include "codegen_instances_fixture.hpp"
#include "codegen_nested_behaviors_fixture.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_CODEGEN_GOLDEN_DIR
#error "TESSERA_CODEGEN_GOLDEN_DIR must be defined by the build"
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

ir::SourceSpan span(std::uint32_t offset, std::uint32_t length) {
    ir::SourceSpan value;
    value.file = "ui/Pressable.tsx";
    value.offset = offset;
    value.length = length;
    value.line = 1;
    value.column = 3;
    value.end_line = 1;
    value.end_column = 3 + length;
    return value;
}

ir::Node node_of(ir::NodeKind kind, std::string id, std::string ui_id, std::uint32_t offset) {
    ir::Node node;
    node.kind = kind;
    node.id = std::move(id);
    node.ui_id = std::move(ui_id);
    node.source = span(offset, 3);
    return node;
}

// Pressable: `const press = usePressFeedback(targetRef);` on a View the ref points at, with a Text
// whose content reads `press.pressed`. The text binding is what makes an output observable: it is
// the expression the generated `apply_state()` re-evaluates when the behavior reports a change.
ir::IrModule make_module() {
    ir::IrModule module;
    module.name = "pressable";

    ir::Component component;
    component.id = "comp::Pressable";
    component.component_id = "81";
    component.name = "Pressable";
    component.source = span(0, 1);
    component.refs.push_back(ir::Ref{"ref::target", "target", "node::1", {}});
    ir::Behavior behavior;
    behavior.id = "beh::press";
    behavior.hook = "usePressFeedback";
    behavior.behavior = "press_feedback";
    behavior.targets.push_back("ref::target");
    behavior.outputs.push_back(ir::BehaviorOutput{"pressed", "bool"});
    behavior.outputs.push_back(ir::BehaviorOutput{"hovered", "bool"});
    behavior.outputs.push_back(ir::BehaviorOutput{"focused", "bool"});
    behavior.source = span(30, 40);
    component.behaviors.push_back(std::move(behavior));

    component.root = node_of(ir::NodeKind::View, "node::1", "701", 50);
    ir::Node label = node_of(ir::NodeKind::Text, "node::2", "702", 60);
    label.text = ir::make_ref("beh::press.pressed");
    component.root.children.push_back(std::move(label));
    module.components.push_back(std::move(component));
    return module;
}

// A component that calls no behavior hook: the control for "no surface, no golden churn".
ir::IrModule make_plain_module() {
    ir::IrModule module;
    module.name = "plain";
    ir::Component component;
    component.id = "comp::Plain";
    component.component_id = "82";
    component.name = "Plain";
    component.source = span(0, 1);
    component.root = node_of(ir::NodeKind::View, "node::1", "801", 10);
    module.components.push_back(std::move(component));
    return module;
}

std::string first_error(const codegen::CodegenResult& result) {
    if (result) {
        return {};
    }
    return result.error().empty() ? std::string("<empty>") : result.error().front();
}

std::string file_text(const std::vector<codegen::GeneratedFile>& files, std::string_view path) {
    for (const codegen::GeneratedFile& file : files) {
        if (file.path == path) {
            return file.text;
        }
    }
    return {};
}

void test_fixture_is_valid() {
    std::string codes;
    for (const ir::IrDiagnostic& diagnostic : ir::validate(make_module())) {
        codes += diagnostic.code + ":" + diagnostic.message + "; ";
    }
    check(codes.empty(), "the behavior fixture is a valid IR module: " + codes);
}

void test_generated_surface() {
    const auto result = codegen::generate(make_module());
    check(result.has_value(), "the behavior fixture generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string header = file_text(*result, "Pressable.g.hpp");
    check(!header.empty(), "the base header is generated");
    // The slot and the options the refresh pass reuses. The slot is the shared `Instance`, so the
    // generated base and the preview session drive a behavior the same way.
    check(contains(header, "tessera::ui::behavior::Instance beh_press_;"),
          "one behavior slot per behavior, named from its IR id");
    check(contains(header, "std::vector<tessera::ui::behavior::ArgValue> args_beh_press_;"),
          "the evaluated options are kept for the refresh pass");
    // The public seam the owner calls. Without these the slot is never attached (#641).
    check(contains(header, "void attach_behaviors(tessera::ui::InputRouter& router);"),
          "the owner attaches the behaviors through the router");
    check(contains(header, "void refresh_behaviors();"),
          "the owner refreshes the outputs after a dispatch");
    check(contains(header, "void detach_behaviors();"),
          "the owner detaches the behaviors before the tree goes away");
    // The attach body passes the one behavior's factory and its target ref, so the generated
    // binary links only that behavior (#1559) and an unknown provider is a compile-time error.
    check(contains(header, "beh_press_.attach(&tessera::ui::behavior::create_press_feedback"),
          "the attach call passes the engine behavior's factory");
    check(contains(header, "targets_beh_press_"), "the attach call passes the target nodes");
    check(contains(header, "tessera::ui::behavior::make_services(router);"),
          "the services are the router's plus the host's (layout, window title)");
    // The refresh pass is hash-free, which is the spec's second trigger.
    check(contains(header, "beh_press_.refresh("), "refresh recomputes without the options hash");
    // The detach pass.
    check(contains(header, "beh_press_.detach();"), "detach releases the engine behavior");
    // The deadline seam (#1376): the owner drives a behavior with a deadline once per frame, so a
    // Toast timer or the clipboard "Copied" reset advances in a running app.
    check(contains(header, "void tick_behaviors(double now_s);"),
          "the owner drives deadlines through tick_behaviors");
    check(contains(header, "beh_press_.tick(now_s);"),
          "tick_behaviors forwards the frame clock to every behavior");
    check(contains(header, "outputs_after != outputs_before"),
          "a tick that moved an output re-renders (a size read after layout)");
    // One read accessor per output, which is what a lowered `press.pressed` reads.
    check(contains(header, "beh_press_pressed() const"), "an output has a read accessor");
    check(contains(header, "beh_press_hovered() const"), "every output has a read accessor");
    check(contains(header, "beh_press_focused() const"), "every output has a read accessor");
    // The includes the surface needs: the instance, only the behavior it uses, and the router.
    check(contains(header, "#include \"tessera/ui/behavior/instance.hpp\""),
          "the base includes the behavior instance");
    check(contains(header, "#include \"tessera/ui/behavior/press_feedback.hpp\""),
          "the base includes the behavior factory header it attaches");
    check(!contains(header, "#include \"tessera/ui/behavior/registry.hpp\""),
          "the base does not include the registry that would pull every behavior");
    check(contains(header, "#include \"tessera/ui/scene/input_dispatch.hpp\""),
          "the base includes the router it attaches through");
}

// `useMergedRefs` (ADR-064 item 7, issue #630): one `ref` attribute fills every owner the merged
// ref names, so the generated base writes the pointer into each of them.
void test_merged_ref_assignment() {
    ir::IrModule module = make_module();
    ir::Ref merged{"ref::target", "target", "node::1", {}};
    merged.aliases.push_back("ref::forwarded");
    module.components[0].refs.clear();
    module.components[0].refs.push_back(std::move(merged));
    const auto result = codegen::generate(module);
    check(result.has_value(), "the merged-ref fixture generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string header = file_text(*result, "Pressable.g.hpp");
    check(contains(header, "this->ref_target_ = "), "the primary ref is assigned");
    check(contains(header, "this->ref_forwarded_ = "),
          "the alias is assigned from the same node, so one ref attribute fills both owners");
}

void test_no_surface_without_a_hook() {
    const auto result = codegen::generate(make_plain_module());
    check(result.has_value(), "the plain fixture generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string header = file_text(*result, "Plain.g.hpp");
    check(!header.empty(), "the plain base header is generated");
    check(!contains(header, "attach_behaviors"),
          "a component that calls no behavior hook gets no behavior surface");
    check(!contains(header, "behavior::"),
          "a component with no behavior includes no behavior code");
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

void write_file(const std::string& path, const std::string& contents) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << contents;
}

// The committed golden of the generated base. It is what proves the emitted C++ is real code and
// not merely a string a test greps: `codegen_behaviors_runtime_tests` compiles this header and
// drives the attach/refresh/detach triple through a real scene.
void test_golden_module(const ir::IrModule& module, bool update) {
    const auto result = codegen::generate(module);
    check(result.has_value(), "the behavior golden sample generates");
    if (!result) {
        return;
    }
    const std::string directory = TESSERA_CODEGEN_GOLDEN_DIR;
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
        check(golden == file.text,
              file.path + " differs from its golden; run `codegen_behaviors_tests --write`");
    }
    if (update) {
        tessera::testing::out() << "behavior goldens written to " << directory << "\n";
    }
}

void test_determinism() {
    const auto first = codegen::generate(make_module());
    const auto second = codegen::generate(make_module());
    check(first.has_value() && second.has_value(), "the sample generates twice");
    if (!first || !second) {
        return;
    }
    check(file_text(*first, "Pressable.g.hpp") == file_text(*second, "Pressable.g.hpp"),
          "two runs are byte-identical");
}

// A callback option is passed as a 1-based handler id, and the base gains the accelerator seam that
// maps a fired binding back to the handler (issue #1145).
// `params` is the callback handler's parameter list: the golden fixture takes the fired chord.
ir::IrModule make_callback_module(std::vector<ir::Param> params = {{"chord", "string"}}) {
    ir::IrModule module;
    module.name = "saver";
    ir::Component component;
    component.id = "comp::Saver";
    component.component_id = "83";
    component.name = "Saver";
    component.source = span(0, 1);
    ir::Binding binding;
    binding.id = "bind::save";
    binding.component = component.id;
    binding.kind = ir::BindingKind::Event;
    binding.region = "on_save";
    binding.params = std::move(params);
    binding.source = span(5, 4);
    module.bindings.push_back(std::move(binding));
    ir::Behavior behavior;
    behavior.id = "beh::keys";
    behavior.hook = "useHotkeys";
    behavior.behavior = "hotkeys";
    behavior.outputs.push_back(ir::BehaviorOutput{"registered", "bool"});
    ir::BehaviorArg chords;
    chords.name = "chords";
    chords.expr = std::move(*ir::make_literal(std::string("ctrl+s")));
    behavior.args.push_back(std::move(chords));
    // Every manifest field in manifest order, as the lowering writes them: an option is read by
    // its position, so the callback must come fourth.
    for (const char* name : {"allowInTextInput", "repeat"}) {
        ir::BehaviorArg flag;
        flag.name = name;
        flag.expr = std::move(*ir::make_literal(false));
        behavior.args.push_back(std::move(flag));
    }
    ir::BehaviorArg callback;
    callback.name = "onTrigger";
    callback.handler = "bind::save";
    behavior.args.push_back(std::move(callback));
    behavior.source = span(30, 40);
    component.behaviors.push_back(std::move(behavior));
    component.root = node_of(ir::NodeKind::View, "node::1", "901", 50);
    module.components.push_back(std::move(component));
    return module;
}

void test_callback_option() {
    const auto result = codegen::generate(make_callback_module());
    check(result.has_value(), "the callback fixture generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string header = file_text(*result, "Saver.g.hpp");
    check(contains(header, "make_handler_arg(1)"), "the callback option carries handler id 1");
    check(!contains(header, "make_handler_arg(0)"), "no inert handler id 0 is emitted");
    check(contains(header, "bool dispatch_behavior_accelerator(std::uint32_t fired);"),
          "the accelerator seam is declared");
    check(contains(header, "beh_keys_.handler_for_binding(fired)"),
          "the behavior maps the fired binding to its handler id");
    check(contains(header, "case 1:") &&
              contains(header, "this->on_save(std::string(payload.values[0].text));"),
          "the handler id runs the developer-owned binding with the payload's chord");
    check(contains(header, "payload = this->beh_keys_.payload_for_binding(fired);"),
          "the dispatch reads the payload of the behavior that owns the binding");
    check(contains(header, "void on_save(const std::string& chord)"),
          "the binding is declared with the typed parameter");
    check(contains(header,
                   "payload.values[0].kind != tessera::ui::behavior::OutputValue::Kind::String"),
          "a payload of the wrong kind runs nothing");
    const auto bare = codegen::generate(make_callback_module({}));
    check(bare.has_value() &&
              contains(file_text(*bare, "Saver.g.hpp"), "this->on_save(tessera::ui::Event{});"),
          "a payload-free handler is still called with an empty event");
    const auto scalar = codegen::generate(make_callback_module({{"n", "int"}}));
    check(scalar.has_value() &&
              contains(file_text(*scalar, "Saver.g.hpp"),
                       "this->on_save(static_cast<int>(payload.values[0].number));"),
          "an int parameter reads the number value");
    const auto flag = codegen::generate(make_callback_module({{"on", "bool"}}));
    check(flag.has_value() && contains(file_text(*flag, "Saver.g.hpp"),
                                       "this->on_save(payload.values[0].boolean);"),
          "a bool parameter reads the bool value");
    // Several parameters take the payload's values in order (#1178).
    const auto two = codegen::generate(make_callback_module({{"a", "string"}, {"n", "int"}}));
    check(two.has_value(), "a two-parameter handler generates: " + first_error(two));
    if (two) {
        const std::string pair = file_text(*two, "Saver.g.hpp");
        check(contains(pair, "void on_save(const std::string& a, int n)"),
              "the binding is declared with every parameter");
        check(contains(pair, "this->on_save(std::string(payload.values[0].text), "
                             "static_cast<int>(payload.values[1].number));"),
              "the thunk passes each value in order");
        check(contains(pair, "payload.count < 2 || payload.values[0].kind != "
                             "tessera::ui::behavior::OutputValue::Kind::String || "
                             "payload.values[1].kind != "
                             "tessera::ui::behavior::OutputValue::Kind::Number"),
              "every value is kind-checked before the call");
        check(contains(pair, "const std::string& a, int n) { return static_cast<Self&>(*this)."
                             "on_save(a, n); }"),
              "the dispatch thunk forwards every parameter");
    }
    const auto mixed =
        codegen::generate(make_callback_module({{"a", "string"}, {"e", "KeyEvent"}}));
    check(mixed.has_value(),
          "a record among several parameters generates (#1188): " + first_error(mixed));
    if (mixed) {
        const std::string text = file_text(*mixed, "Saver.g.hpp");
        check(contains(text,
                       "void on_save(const std::string& a, const tessera::ui::KeyEventInfo& e)"),
              "the binding takes the record by const reference");
        check(contains(text, "this->on_save(std::string(payload.values[0].text), "
                             "payload.values[1].key_event);"),
              "the thunk passes the payload's KeyEvent");
        check(contains(text, "payload.values[1].kind != "
                             "tessera::ui::behavior::OutputValue::Kind::KeyEvent"),
              "the record's kind is checked before it is read");
    }
    const auto five = codegen::generate(make_callback_module(
        {{"a", "int"}, {"b", "int"}, {"c", "int"}, {"d", "int"}, {"e", "int"}}));
    check(!five.has_value() && contains(first_error(five), "more than 4 parameters"),
          "more values than a payload carries are refused: " + first_error(five));
    const auto key = codegen::generate(make_callback_module({{"e", "KeyEvent"}}));
    check(key.has_value() && contains(file_text(*key, "Saver.g.hpp"),
                                      "this->on_save(payload.values[0].key_event);"),
          "a lone KeyEvent parameter reads the record value: " + first_error(key));
    const auto pointer = codegen::generate(make_callback_module({{"e", "PointerEvent"}}));
    check(pointer.has_value() && contains(file_text(*pointer, "Saver.g.hpp"),
                                          "this->on_save(payload.values[0].pointer_event);"),
          "a lone PointerEvent parameter reads the record value: " + first_error(pointer));
    const auto record = codegen::generate(make_callback_module({{"e", "ClickEvent"}}));
    check(!record.has_value() && contains(first_error(record), "KeyEvent and PointerEvent"),
          "another record parameter is refused with a reason: " + first_error(record));
    const auto plain = codegen::generate(make_module());
    check(plain.has_value() &&
              !contains(file_text(*plain, "Pressable.g.hpp"), "dispatch_behavior_accelerator"),
          "a component with no callback option gets no accelerator seam");
}

void test_nested_seam() {
    const auto result = codegen::generate(nested_fixture::make_nested_module(make_module()));
    check(result.has_value(), "the nested fixture generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string host = file_text(*result, "TapHost.g.hpp");
    check(contains(host, "void attach_behaviors(tessera::ui::InputRouter& router);"),
          "a host with a behavior-using instance gets the seam");
    check(contains(host, "child_2_.attach_behaviors(router);"),
          "attach recurses into the instance");
    check(contains(host, "child_2_.refresh_behaviors();"), "refresh recurses into the instance");
    check(contains(host, "child_2_.detach_behaviors();"), "detach recurses into the instance");
    check(!contains(host, "Instance beh_"), "the host owns no behavior slot of its own");
    check(!contains(host, "Services services"), "the host builds no unused services object");
    check(contains(host, "#include \"tessera/ui/scene/input_dispatch.hpp\""),
          "the host includes the router type");
    // A host over a component without behaviors keeps no seam (no golden churn).
    ir::IrModule plain = nested_fixture::make_nested_module(make_module());
    plain.components[0].behaviors.clear();
    plain.components[0].root.children.clear();
    const auto plain_result = codegen::generate(plain);
    check(plain_result.has_value() &&
              !contains(file_text(*plain_result, "TapHost.g.hpp"), "attach_behaviors"),
          "no seam when no nested component uses a behavior");
}

void test_list_seam() {
    const auto result = codegen::generate(nested_fixture::make_list_module());
    check(result.has_value(), "the list fixture generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string host = file_text(*result, "LiveList.g.hpp");
    check(contains(host, "tessera::ui::InputRouter* behavior_router_ = nullptr;"),
          "a per-item behavior instance keeps the router for items created later");
    check(contains(host, "behavior_router_ = &router;"), "attach stores the router");
    check(contains(host, "->attach_behaviors(router);"), "attach reaches the per-item instances");
    check(contains(host, "->attach_behaviors(*this->behavior_router_);"),
          "an item created after attach joins through the stored router");
    check(contains(host, "->detach_behaviors(); }"), "a removed item detaches before it unmounts");
    check(contains(host, "child_5_.attach_behaviors(router);"),
          "the conditional (static) instance forwards too");
}

void test_golden(bool update) {
    test_golden_module(make_module(), update);
    test_golden_module(make_callback_module(), update);
    test_golden_module(nested_fixture::make_nested_module(make_module()), update);
    test_golden_module(nested_fixture::make_list_module(), update);
}

} // namespace

int main(int argc, char** argv) {
    const bool update = argc > 1 && std::string_view(argv[1]) == "--write";
    test_fixture_is_valid();
    test_generated_surface();
    test_merged_ref_assignment();
    test_no_surface_without_a_hook();
    test_callback_option();
    test_nested_seam();
    test_list_seam();
    test_golden(update);
    test_determinism();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
