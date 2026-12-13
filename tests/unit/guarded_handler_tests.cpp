// SPDX-License-Identifier: MIT

// Guarded handler statements (issue #236): `e.key === "Escape" && setOpen(false)` runs the setter
// only when the pure guard holds. Three layers: lowering puts the guard on the IR action,
// the evaluator skips the action when the guard is false, and codegen wraps it in an `if`.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/event_payloads.hpp"

#include <memory>
#include <string>
#include <tuple>
#include <utility>

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace eval = tessera::compiler::eval;

const std::string kPage =
    "import { useState, KeyEvent } from \"tessera\";\n"
    "function Menu() {\n"
    "  const [open, setOpen] = useState<boolean>(true);\n"
    "  return (\n"
    "    <View role=\"menu\" tabIndex={0} aria-label=\"Menu\"\n"
    "      onKeyDown={(e: KeyEvent) => e.key === \"Escape\" && setOpen(false)}>\n"
    "      <Text>{open ? \"open\" : \"closed\"}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

lowering::ModuleLoweringResult lower_menu(std::unique_ptr<FileFixture>& keep,
                                          const std::string& text = kPage) {
    keep = parse_file("ui/Menu.tsx", text);
    return lowering::lower_module(keep->module_source(), "demo");
}

const ir::Handler* only_handler(const lowering::LoweredModule& module) {
    const ir::Component* component = find_component(module, "Menu");
    return component != nullptr && component->handlers.size() == 1 ? &component->handlers[0]
                                                                   : nullptr;
}

void test_guard_lowers_onto_the_action() {
    std::unique_ptr<FileFixture> keep;
    const auto result = lower_menu(keep);
    check(result.has_value(), "a guarded handler lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Handler* handler = only_handler(*result);
    check(handler != nullptr && handler->actions.size() == 1, "one inline handler, one action");
    if (handler == nullptr || handler->actions.size() != 1) {
        return;
    }
    const ir::Action& action = handler->actions[0];
    check(action.guard != nullptr && action.guard->kind == ir::ExprKind::Binary,
          "the action carries the guard");
    check_eq(action.target, "state::open", "the setter target is kept");
}

void test_evaluator_skips_a_false_guard() {
    std::unique_ptr<FileFixture> keep;
    const auto result = lower_menu(keep);
    const ir::Handler* handler = result ? only_handler(*result) : nullptr;
    check(handler != nullptr, "the handler lowers");
    if (handler == nullptr) {
        return;
    }
    for (const auto& [key, expected] :
         {std::pair<const char*, bool>{"a", true}, std::pair<const char*, bool>{"Escape", false}}) {
        eval::Scope scope;
        scope["state::open"] = eval::Value::of_bool(true);
        scope["e.key"] = eval::Value::of_string(key);
        eval::Evaluator evaluator;
        const auto ran = evaluator.run(handler->actions, scope);
        check(ran.has_value(), std::string("the handler runs for key ") + key);
        const bool* open = scope["state::open"].as_bool();
        check(open != nullptr && *open == expected,
              std::string("key ") + key + (expected ? " leaves the state" : " closes the menu"));
    }
}

void test_codegen_wraps_the_action_in_an_if() {
    std::unique_ptr<FileFixture> keep;
    auto lowered = lower_menu(keep);
    check(lowered.has_value(), "the component lowers");
    if (!lowered) {
        return;
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    const auto generated = codegen::generate(module);
    check(generated.has_value(),
          "codegen accepts a guarded handler: " +
              (generated || generated.error().empty() ? std::string() : generated.error().front()));
    if (!generated) {
        return;
    }
    std::string source;
    for (const codegen::GeneratedFile& file : *generated) {
        source += file.text;
    }
    check(source.find("tessera::ui::key_is(e, \"Escape\")") != std::string::npos &&
              source.find("if (") != std::string::npos,
          "the generated handler tests the key before assigning");
}

// Issue #1705: the conditional call `e.key === "Escape" || open ? setOpen(true) : setOpen(false)`
// is one `If` action, so the evaluator picks a branch and codegen emits a real `if`/`else` — the
// same differential property as a sequential guarded statement.
const std::string kTogglePage =
    "import { useState, KeyEvent } from \"tessera\";\n"
    "function Menu() {\n"
    "  const [open, setOpen] = useState<boolean>(true);\n"
    "  return (\n"
    "    <View role=\"menu\" tabIndex={0} aria-label=\"Menu\"\n"
    "      onKeyDown={(e: KeyEvent) => e.key === \"Escape\" ? setOpen(false) : setOpen(true)}>\n"
    "      <Text>{open ? \"open\" : \"closed\"}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

void test_ternary_lowers_to_one_if_action() {
    std::unique_ptr<FileFixture> keep;
    const auto result = lower_menu(keep, kTogglePage);
    check(result.has_value(), "a ternary handler lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Handler* handler = only_handler(*result);
    check(handler != nullptr && handler->actions.size() == 1, "one inline handler, one action");
    if (handler == nullptr || handler->actions.size() != 1) {
        return;
    }
    const ir::Action& action = handler->actions[0];
    check(action.kind == ir::ActionKind::If && action.guard != nullptr,
          "the ternary is an `If` action with the condition as its guard");
    check(action.then_actions.size() == 1 && action.else_actions.size() == 1 &&
              action.then_actions[0].target == "state::open" &&
              action.else_actions[0].target == "state::open",
          "each arm is the setter action for the same cell");
}

void test_evaluator_picks_the_ternary_branch() {
    std::unique_ptr<FileFixture> keep;
    const auto result = lower_menu(keep, kTogglePage);
    const ir::Handler* handler = result ? only_handler(*result) : nullptr;
    check(handler != nullptr, "the handler lowers");
    if (handler == nullptr) {
        return;
    }
    for (const auto& [key, expected] :
         {std::pair<const char*, bool>{"a", true}, std::pair<const char*, bool>{"Escape", false}}) {
        eval::Scope scope;
        scope["state::open"] = eval::Value::of_bool(!expected);
        scope["e.key"] = eval::Value::of_string(key);
        eval::Evaluator evaluator;
        const auto ran = evaluator.run(handler->actions, scope);
        check(ran.has_value(), std::string("the handler runs for key ") + key);
        const bool* open = scope["state::open"].as_bool();
        check(open != nullptr && *open == expected,
              std::string("key ") + key + " leaves the state " + (expected ? "open" : "closed"));
    }
}

void test_codegen_emits_the_ternary_as_if_else() {
    std::unique_ptr<FileFixture> keep;
    auto lowered = lower_menu(keep, kTogglePage);
    check(lowered.has_value(), "the component lowers");
    if (!lowered) {
        return;
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    const auto generated = codegen::generate(module);
    check(generated.has_value(),
          "codegen accepts a ternary handler: " +
              (generated || generated.error().empty() ? std::string() : generated.error().front()));
    if (!generated) {
        return;
    }
    std::string source;
    for (const codegen::GeneratedFile& file : *generated) {
        source += file.text;
    }
    check(source.find("tessera::ui::key_is(e, \"Escape\")") != std::string::npos &&
              source.find("if (") != std::string::npos && source.find("else") != std::string::npos,
          "the generated handler is an `if`/`else` on the key test");
}

void test_negated_guard_evaluates() {
    std::unique_ptr<FileFixture> keep;
    std::string text = kPage;
    text.replace(text.find("e.key === \"Escape\" && setOpen(false)"), 36,
                 "!open && setOpen(false)");
    const auto result = lower_menu(keep, text);
    const ir::Handler* handler = result ? only_handler(*result) : nullptr;
    check(handler != nullptr, "the negated guard lowers: " + first_message(result));
    if (handler == nullptr) {
        return;
    }
    eval::Scope scope;
    scope["state::open"] = eval::Value::of_bool(true);
    eval::Evaluator evaluator;
    check(evaluator.run(handler->actions, scope).has_value(), "the handler runs");
    const bool* open = scope["state::open"].as_bool();
    check(open != nullptr && *open, "a negated guard that does not hold skips the setter");
}

void test_unguarded_non_setter_is_still_rejected() {
    std::unique_ptr<FileFixture> keep;
    std::string text = kPage;
    text.replace(text.find("setOpen(false)"), 14, "console.log(1)");
    check(!lower_menu(keep, text).has_value(), "a guard on a non-setter call is rejected");
}

void test_key_is_maps_w3c_names_to_codes() {
    using tessera::ui::KeyEventInfo;
    namespace key = tessera::ui::key;
    check(tessera::ui::key_is(KeyEventInfo{key::kEscape}, "Escape"), "Escape");
    check(tessera::ui::key_is(KeyEventInfo{key::kArrowDown}, "ArrowDown"), "ArrowDown");
    check(tessera::ui::key_is(KeyEventInfo{key::kSpace}, " "), "Space is the string \" \"");
    check(tessera::ui::key_is(KeyEventInfo{'A'}, "a"), "a letter matches either case");
    check(!tessera::ui::key_is(KeyEventInfo{key::kEnter}, "Escape"), "a different key");
    check(!tessera::ui::key_is(KeyEventInfo{key::kEnter}, "Bogus"), "an unknown name");
}

// Issue #532: a pointer handler divides the node-local `e.x` by the width the node reported through
// `onSizeChange`, so a slider track can turn a pointer position into a value.
const std::string kDragPage =
    "import { useState, PointerEvent, SizeChangeEvent } from \"tessera\";\n"
    "function Drag() {\n"
    "  const [w, setW] = useState<float>(0);\n"
    "  const [v, setV] = useState<float>(0);\n"
    "  return (\n"
    "    <View\n"
    "      onSizeChange={(e: SizeChangeEvent) => setW(e.width)}\n"
    "      onPointerMove={(e: PointerEvent) => w > 0 && setV(clamp(e.x / w, 0, 1))}>\n"
    "      <Text>{v}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

void test_pointer_position_reads_in_a_handler() {
    std::unique_ptr<FileFixture> keep = parse_file("ui/Drag.tsx", kDragPage);
    auto lowered = lowering::lower_module(keep->module_source(), "demo");
    check(lowered.has_value(), "a pointer handler reading e.x lowers: " + first_message(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* component = find_component(*lowered, "Drag");
    const ir::Handler* move = nullptr;
    if (component != nullptr) {
        for (const ir::Handler& handler : component->handlers) {
            if (!handler.params.empty() && handler.params[0].type == "PointerEvent") {
                move = &handler;
            }
        }
    }
    check(move != nullptr, "the pointer handler is in the IR");
    if (move != nullptr) {
        for (const auto& [x, width, expected] :
             {std::tuple<double, double, double>{50.0, 200.0, 0.25},
              std::tuple<double, double, double>{-10.0, 200.0, 0.0},
              std::tuple<double, double, double>{500.0, 200.0, 1.0},
              std::tuple<double, double, double>{50.0, 0.0, -1.0}}) {
            eval::Scope scope;
            scope["state::w"] = eval::Value::of_float(width);
            scope["state::v"] = eval::Value::of_float(-1.0);
            scope["e.x"] = eval::Value::of_float(x);
            eval::Evaluator evaluator;
            const auto ran = evaluator.run(move->actions, scope);
            const double* value = scope["state::v"].as_float();
            check(ran.has_value() && value != nullptr && *value == expected,
                  "x=" + std::to_string(x) + " width=" + std::to_string(width) +
                      " clamps to the fraction (zero width leaves the value alone)");
        }
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    const auto generated = codegen::generate(module);
    check(generated.has_value(),
          "codegen accepts e.x: " +
              (generated || generated.error().empty() ? std::string() : generated.error().front()));
    if (!generated) {
        return;
    }
    std::string source;
    for (const codegen::GeneratedFile& file : *generated) {
        source += file.text;
    }
    check(source.find("static_cast<double>(e.x)") != std::string::npos,
          "the generated handler reads the PointerEventInfo x member");
}

// Issue #1729: the payload carries the bound node's extent, so the handler normalizes with
// `e.x / e.width` and no `onSizeChange` state. The hero pattern from the report (a hardcoded
// window width) becomes `e.width > 0 && clamp(e.x / e.width, 0, 1)`.
const std::string kHeroPage = "import { useState, PointerEvent } from \"tessera\";\n"
                              "function Hero() {\n"
                              "  const [frac, setFrac] = useState<float>(0);\n"
                              "  return (\n"
                              "    <View\n"
                              "      onPointerMove={(e: PointerEvent) => e.width > 0 && "
                              "setFrac(clamp(e.x / e.width, 0, 1))}>\n"
                              "      <Text>{frac}</Text>\n"
                              "    </View>\n"
                              "  );\n"
                              "}\n";

void test_pointer_extent_reads_in_a_handler() {
    std::unique_ptr<FileFixture> keep = parse_file("ui/Hero.tsx", kHeroPage);
    auto lowered = lowering::lower_module(keep->module_source(), "demo");
    check(lowered.has_value(),
          "a pointer handler reading e.width lowers: " + first_message(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* component = find_component(*lowered, "Hero");
    const ir::Handler* move = nullptr;
    if (component != nullptr) {
        for (const ir::Handler& handler : component->handlers) {
            if (!handler.params.empty() && handler.params[0].type == "PointerEvent") {
                move = &handler;
            }
        }
    }
    check(move != nullptr, "the extent pointer handler is in the IR");
    if (move != nullptr) {
        for (const auto& [x, width, expected] :
             {std::tuple<double, double, double>{50.0, 200.0, 0.25},
              std::tuple<double, double, double>{-10.0, 200.0, 0.0},
              std::tuple<double, double, double>{500.0, 200.0, 1.0},
              std::tuple<double, double, double>{50.0, 0.0, -1.0}}) {
            eval::Scope scope;
            scope["state::frac"] = eval::Value::of_float(-1.0);
            scope["e.x"] = eval::Value::of_float(x);
            scope["e.width"] = eval::Value::of_float(width);
            eval::Evaluator evaluator;
            const auto ran = evaluator.run(move->actions, scope);
            const double* value = scope["state::frac"].as_float();
            check(ran.has_value() && value != nullptr && *value == expected,
                  "x=" + std::to_string(x) + " width=" + std::to_string(width) +
                      " normalizes against the payload extent (zero width leaves value alone)");
        }
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    const auto generated = codegen::generate(module);
    check(generated.has_value(),
          "codegen accepts e.width: " +
              (generated || generated.error().empty() ? std::string() : generated.error().front()));
    if (!generated) {
        return;
    }
    std::string source;
    for (const codegen::GeneratedFile& file : *generated) {
        source += file.text;
    }
    check(source.find("static_cast<double>(e.width)") != std::string::npos,
          "the generated handler reads the PointerEventInfo width member");
}

} // namespace

int main() {
    test_pointer_position_reads_in_a_handler();
    test_pointer_extent_reads_in_a_handler();
    test_key_is_maps_w3c_names_to_codes();
    test_guard_lowers_onto_the_action();
    test_evaluator_skips_a_false_guard();
    test_codegen_wraps_the_action_in_an_if();
    test_ternary_lowers_to_one_if_action();
    test_evaluator_picks_the_ternary_branch();
    test_codegen_emits_the_ternary_as_if_else();
    test_negated_guard_evaluates();
    test_unguarded_non_setter_is_still_rejected();
    if (jsx_test::failures != 0) {
        tessera::testing::err() << jsx_test::failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "guarded handler tests passed\n";
    return 0;
}
