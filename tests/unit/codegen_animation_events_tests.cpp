// SPDX-License-Identifier: MIT

// Generated `onAnimation*` / `onTransition*` handlers (issue #1318, docs/specs/jsx-intrinsics-v1/
// common-and-events.md section 5): each prop binds a scene EventType through the generic event
// adapter, the typed payload is the AnimationEventInfo / TransitionEventInfo record, and the body
// reads `e.elapsedTime` and `e.animationName` / `e.propertyName`. Hand-built IR, so every handler
// form is covered without the front end.
//
// Deliberate golden update path: `codegen_animation_events_tests --write` rewrites
// tests/golden/codegen/Fader.g.hpp; review the diff and rebuild.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef TESSERA_CODEGEN_GOLDEN_DIR
#error "TESSERA_CODEGEN_GOLDEN_DIR must be defined by the build"
#endif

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

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

ir::SourceSpan span(std::uint32_t offset, std::uint32_t line) {
    ir::SourceSpan value;
    value.file = "ui/Fader.tsx";
    value.offset = offset;
    value.length = 10;
    value.line = line;
    value.column = 3;
    value.end_line = line;
    value.end_column = 13;
    return value;
}

ir::Handler set_handler(std::string id, std::string target, ir::ExprPtr value,
                        std::vector<ir::Param> params, std::uint32_t offset) {
    ir::Handler handler;
    handler.id = std::move(id);
    handler.source = span(offset, 4);
    handler.params = std::move(params);
    ir::Action action;
    action.kind = ir::ActionKind::Set;
    action.target = std::move(target);
    action.value = std::move(value);
    handler.actions.push_back(std::move(action));
    return handler;
}

// Fader: a View that records the elapsed time of its animation end, the property of its
// transition end, and that an animation started.
ir::IrModule make_module() {
    ir::IrModule module;
    module.name = "fader";
    ir::Component fader;
    fader.id = "comp::Fader";
    fader.component_id = "71";
    fader.name = "Fader";
    fader.source = span(0, 1);
    fader.state.push_back({"state::elapsed", "elapsed", "double", ir::make_literal(0.0)});
    fader.state.push_back({"state::last", "last", "string", ir::make_literal(std::string())});
    fader.state.push_back({"state::started", "started", "bool", ir::make_literal(false)});
    fader.handlers.push_back(set_handler("handler::1", "state::elapsed",
                                         ir::make_ref("e.elapsedTime"), {{"e", "AnimationEvent"}},
                                         20));
    fader.handlers.push_back(set_handler("handler::2", "state::last",
                                         ir::make_ref("e.propertyName"), {{"e", "TransitionEvent"}},
                                         30));
    fader.handlers.push_back(
        set_handler("handler::3", "state::started", ir::make_literal(true), {}, 40));
    fader.root.kind = ir::NodeKind::View;
    fader.root.id = "node::1";
    fader.root.ui_id = "501";
    fader.root.source = span(10, 3);
    fader.root.events.emplace("onAnimationEnd", "handler::1");
    fader.root.events.emplace("onTransitionEnd", "handler::2");
    fader.root.events.emplace("onAnimationStart", "handler::3");
    ir::Node label;
    label.kind = ir::NodeKind::Text;
    label.id = "node::2";
    label.ui_id = "502";
    label.source = span(15, 3);
    label.text = ir::make_literal(std::string("x"));
    fader.root.children.push_back(std::move(label));
    module.components.push_back(std::move(fader));
    return module;
}

codegen::CodegenResult generate(const ir::IrModule& module) {
    return codegen::generate(module, {}, std::nullopt);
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

void test_generated_shape() {
    std::string codes;
    for (const ir::IrDiagnostic& diagnostic : ir::validate(make_module())) {
        codes += diagnostic.code + ":" + diagnostic.message + "; ";
    }
    check(codes.empty(), "the fixture is a valid IR module: " + codes);
    const auto result = generate(make_module());
    check(result.has_value(), "the animation-event fixture generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string text = file_text(*result, "Fader.g.hpp");
    check(contains(text, "void handler_1(const tessera::ui::AnimationEventInfo& e);"),
          "an animation handler takes the AnimationEventInfo record");
    check(contains(text, "void handler_2(const tessera::ui::TransitionEventInfo& e);"),
          "a transition handler takes the TransitionEventInfo record");
    check(contains(text, "component->handler_1(tessera::ui::animation_event_info(event));"),
          "the adapter converts the scene event to the typed payload");
    check(contains(text, "component->handler_2(tessera::ui::transition_event_info(event));"),
          "and a transition event to its record");
    check(contains(text, "component->handler_3(event);"), "a parameterless handler gets the event");
    check(contains(text, "tessera::ui::EventType::AnimationEnd") &&
              contains(text, "tessera::ui::EventType::TransitionEnd") &&
              contains(text, "tessera::ui::EventType::AnimationStart"),
          "each prop binds its scene EventType");
    check(contains(text, "e.elapsed_time"), "e.elapsedTime reads the record's seconds");
    check(contains(text, "std::string(e.name)"), "e.propertyName copies the borrowed name");
    check(!contains(text, "TESSERA_CODEGEN_UNSUPPORTED"), "nothing is refused");
}

void test_goldens(bool update) {
    const auto result = generate(make_module());
    check(result.has_value(), "the golden sample generates");
    if (!result) {
        return;
    }
    const std::string directory = TESSERA_CODEGEN_GOLDEN_DIR;
    for (const codegen::GeneratedFile& file : *result) {
        const std::string path = directory + "/" + file.path;
        if (update) {
            std::filesystem::create_directories(directory);
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out << file.text;
            continue;
        }
        std::ifstream in(path, std::ios::binary);
        tessera::testing::TextBuilder golden;
        golden << in.rdbuf();
        check(golden.str() == file.text, file.path + " differs from its golden; run `" +
                                             "codegen_animation_events_tests --write`");
    }
}

void test_determinism() {
    const auto first = generate(make_module());
    const auto second = generate(make_module());
    check(first.has_value() && second.has_value() &&
              file_text(*first, "Fader.g.hpp") == file_text(*second, "Fader.g.hpp"),
          "two runs are byte-identical");
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--write") {
        test_goldens(true);
        return failures == 0 ? 0 : 1;
    }
    test_generated_shape();
    test_goldens(false);
    test_determinism();
    return failures == 0 ? 0 : 1;
}
