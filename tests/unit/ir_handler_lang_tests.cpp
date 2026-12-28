// SPDX-License-Identifier: MIT
//
// The IR side of ADR-111 items 1, 3 and 4: validation of the `forEach` action, the `listConcat`
// expression and `unique`, their JSON, and the evaluator's value for each. Generated C++ must agree
// with these values (codegen_handler_lang_runtime).

#include "ir_validate_util.hpp"
#include "tessera/compiler/eval/evaluator.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace ir_test;
namespace eval = tessera::compiler::eval;

ir::ExprPtr ref(const std::string& id) {
    return ir::make_ref(id);
}

ir::ExprPtr ints(std::vector<std::int64_t> values) {
    std::vector<ir::ExprPtr> items;
    for (const std::int64_t value : values) {
        items.push_back(ir::make_literal(value));
    }
    return ir::make_array(std::move(items));
}

// `for (const it of state::rows) { n = it }`-style loop over the sample's int list.
ir::Action for_each(const std::string& item, ir::ExprPtr source) {
    ir::Action loop;
    loop.kind = ir::ActionKind::ForEach;
    loop.item = item;
    loop.value = std::move(source);
    ir::Action body;
    body.kind = ir::ActionKind::Set;
    body.target = "state::n";
    body.item = "before"; // `setN((before) => before + item)`
    body.value = ir::make_binary("+", ref("before"), ref(item));
    loop.then_actions.push_back(std::move(body));
    return loop;
}

void add_loop(ir::IrModule& module, ir::Action loop) {
    ir::Handler handler;
    handler.id = "handler::80";
    handler.source = list(module).source;
    handler.actions.push_back(std::move(loop));
    list(module).handlers.push_back(std::move(handler));
}

void test_validation() {
    expect(
        "a loop over a list state",
        [](auto& m) { add_loop(m, for_each("it", ref("state::rows"))); }, "");
    expect(
        "a loop over a filtered list",
        [](auto& m) {
            add_loop(m, for_each("it", ir::make_list_filter(
                                           ref("state::rows"), "r",
                                           ir::make_binary(">", ref("r"),
                                                           ir::make_literal(std::int64_t{1})))));
        },
        "");
    expect(
        "a loop over a constant list", [](auto& m) { add_loop(m, for_each("it", ints({1, 2}))); },
        "");
    expect(
        "a loop over an array that is not constant",
        [](auto& m) {
            std::vector<ir::ExprPtr> items;
            items.push_back(ref("state::n"));
            add_loop(m, for_each("it", ir::make_array(std::move(items))));
        },
        kMalformed);
    expect(
        "a loop over a spread source",
        [](auto& m) {
            std::vector<ir::ExprPtr> parts;
            parts.push_back(ref("state::rows"));
            parts.push_back(ints({9}));
            add_loop(m, for_each("it", ir::make_list_concat(std::move(parts))));
        },
        "");
    expect(
        "a loop over a unique source",
        [](auto& m) {
            std::vector<ir::ExprPtr> args;
            args.push_back(ref("state::rows"));
            add_loop(m, for_each("it", ir::make_call("unique", std::move(args))));
        },
        "");
    expect(
        "a loop over mapKeys",
        [](auto& m) {
            std::vector<ir::ExprPtr> args;
            args.push_back(ref("state::rows"));
            add_loop(m, for_each("it", ir::make_call("mapKeys", std::move(args))));
        },
        "");
    expect(
        "a concat that starts with a literal element before a list is not a loop source",
        [](auto& m) {
            std::vector<ir::ExprPtr> parts;
            parts.push_back(ints({0}));
            parts.push_back(ref("state::rows"));
            add_loop(m, for_each("it", ir::make_list_concat(std::move(parts))));
        },
        kMalformed);
    expect(
        "a loop over a concat of constant lists",
        [](auto& m) {
            std::vector<ir::ExprPtr> parts;
            parts.push_back(ints({1, 2}));
            parts.push_back(ints({3}));
            add_loop(m, for_each("it", ir::make_list_concat(std::move(parts))));
        },
        "");
    expect(
        "a loop with no item name", [](auto& m) { add_loop(m, for_each("", ref("state::rows"))); },
        kMalformed);
    expect(
        "a loop item read outside the loop",
        [](auto& m) {
            ir::Action loop = for_each("it", ref("state::rows"));
            ir::Handler handler;
            handler.id = "handler::81";
            handler.source = list(m).source;
            handler.actions.push_back(std::move(loop));
            ir::Action after;
            after.kind = ir::ActionKind::Set;
            after.target = "state::n";
            after.value = ref("it");
            handler.actions.push_back(std::move(after));
            list(m).handlers.push_back(std::move(handler));
        },
        kUnresolved);
    expect(
        "a loop that carries a target",
        [](auto& m) {
            ir::Action loop = for_each("it", ref("state::rows"));
            loop.target = "state::n";
            add_loop(m, std::move(loop));
        },
        kMalformed);
    expect(
        "a concat with no part",
        [](auto& m) {
            ir::Action set;
            set.kind = ir::ActionKind::Set;
            set.target = "state::rows";
            set.value = ir::make_list_concat({});
            ir::Handler handler;
            handler.id = "handler::82";
            handler.source = list(m).source;
            handler.actions.push_back(std::move(set));
            list(m).handlers.push_back(std::move(handler));
        },
        kMalformed);
}

// Issue #1533: jump placement is the validator's, with `TESSERA_IR_MALFORMED` throughout.
void test_jump_validation() {
    const auto simple = [](ir::ActionKind kind) {
        ir::Action action;
        action.kind = kind;
        return action;
    };
    expect(
        "a break inside a loop body",
        [&simple](auto& m) {
            ir::Action loop = for_each("it", ref("state::rows"));
            loop.then_actions.clear();
            loop.then_actions.push_back(simple(ir::ActionKind::Break));
            add_loop(m, std::move(loop));
        },
        "");
    expect(
        "a break outside any loop",
        [&simple](auto& m) {
            ir::Handler handler;
            handler.id = "handler::83";
            handler.source = list(m).source;
            handler.actions.push_back(simple(ir::ActionKind::Break));
            list(m).handlers.push_back(std::move(handler));
        },
        kMalformed);
    expect(
        "a return at the top level of a sync handler",
        [&simple](auto& m) {
            ir::Handler handler;
            handler.id = "handler::84";
            handler.source = list(m).source;
            handler.actions.push_back(simple(ir::ActionKind::Return));
            list(m).handlers.push_back(std::move(handler));
        },
        "");
    expect(
        "a guarded return",
        [&simple](auto& m) {
            ir::Handler handler;
            handler.id = "handler::85";
            handler.source = list(m).source;
            ir::Action early = simple(ir::ActionKind::Return);
            early.guard = ir::make_literal(true);
            handler.actions.push_back(std::move(early));
            list(m).handlers.push_back(std::move(handler));
        },
        kMalformed);
    expect(
        "a break inside a try",
        [&simple](auto& m) {
            ir::Action loop = for_each("it", ref("state::rows"));
            ir::Action attempt;
            attempt.kind = ir::ActionKind::Try;
            attempt.has_catch = true;
            attempt.then_actions.push_back(simple(ir::ActionKind::Break));
            loop.then_actions.clear();
            loop.then_actions.push_back(std::move(attempt));
            add_loop(m, std::move(loop));
        },
        std::string(kMalformed) + kUnsupported);
    expect(
        "a return in an async handler",
        [&simple](auto& m) {
            ir::Handler handler;
            handler.id = "handler::86";
            handler.async = true;
            handler.source = list(m).source;
            handler.actions.push_back(simple(ir::ActionKind::Return));
            list(m).handlers.push_back(std::move(handler));
        },
        std::string(kMalformed) + kMalformed);
}

void test_json() {
    ir::IrModule module = make_valid_module();
    add_loop(module, for_each("it", ref("state::rows")));
    const std::string text = ir::to_text(ir::to_json(module));
    check(text.find("\"kind\": \"forEach\"") != std::string::npos, "the loop is written");
    check(text.find("\"item\": \"it\"") != std::string::npos, "with its item");
    std::vector<ir::ExprPtr> parts;
    parts.push_back(ref("state::rows"));
    parts.push_back(ints({3}));
    const std::string concat =
        ir::to_text(ir::expr_to_json(ir::make_list_concat(std::move(parts)).get()));
    check(concat.find("\"kind\": \"listConcat\"") != std::string::npos, "the concat is written");
    check(concat.find("\"parts\"") != std::string::npos, "with its parts");
}

eval::Value int_list(std::vector<std::int32_t> values) {
    eval::List list;
    for (const std::int32_t value : values) {
        list.push_back(eval::Value::of_int(value));
    }
    return eval::Value::of_list(std::move(list));
}

bool is_ints(const eval::Value& value, const std::vector<std::int32_t>& want) {
    const eval::List* list = value.as_list();
    if (list == nullptr || list->size() != want.size()) {
        return false;
    }
    for (std::size_t i = 0; i < want.size(); ++i) {
        const std::int32_t* held = (*list)[i].as_int();
        if (held == nullptr || *held != want[i]) {
            return false;
        }
    }
    return true;
}

void test_evaluator() {
    eval::Evaluator ev;
    eval::Scope scope;
    scope["state::rows"] = int_list({1, 2, 3});
    scope["state::n"] = eval::Value::of_int(0);

    std::vector<ir::ExprPtr> parts;
    parts.push_back(ints({9}));
    parts.push_back(ref("state::rows"));
    parts.push_back(ints({7, 8}));
    const auto joined = ev.evaluate(*ir::make_list_concat(std::move(parts)), scope);
    check(joined && is_ints(*joined, {9, 1, 2, 3, 7, 8}), "concat keeps source order");

    std::vector<ir::ExprPtr> args;
    args.push_back(ir::make_list_concat([&] {
        std::vector<ir::ExprPtr> two;
        two.push_back(ref("state::rows"));
        two.push_back(ints({2, 5, 5}));
        return two;
    }()));
    const auto unique = ev.evaluate(*ir::make_call("unique", std::move(args)), scope);
    check(unique && is_ints(*unique, {1, 2, 3, 5}), "unique keeps the first of each member");

    std::vector<ir::Action> actions;
    actions.push_back(for_each("it", ref("state::rows")));
    const auto ran = ev.run(actions, scope);
    check(ran.has_value(), "the loop runs");
    const std::int32_t* total = scope["state::n"].as_int();
    check(total != nullptr && *total == 6, "each iteration sees its item and the earlier writes");
    check(scope.count("it") == 0, "the item is gone after the loop");

    // A body that writes the walked list does not change what the loop walks.
    ir::Action self = for_each("it", ref("state::rows"));
    self.then_actions[0].target = "state::rows";
    self.then_actions[0].item = "grown";
    std::vector<ir::ExprPtr> grown;
    grown.push_back(ref("grown"));
    grown.push_back(ints({0}));
    self.then_actions[0].value = ir::make_list_concat(std::move(grown));
    std::vector<ir::Action> grow;
    grow.push_back(std::move(self));
    check(ev.run(grow, scope).has_value(), "a self-writing loop runs");
    check(scope["state::rows"].as_list() != nullptr && scope["state::rows"].as_list()->size() == 6,
          "once per element of the original list");
}

} // namespace

int main() {
    test_validation();
    test_jump_validation();
    test_json();
    test_evaluator();
    return finish("ir handler lang tests");
}
