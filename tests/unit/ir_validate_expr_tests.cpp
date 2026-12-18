// SPDX-License-Identifier: MIT

// IR validation of expressions and types.

#include "ir_validate_util.hpp"

#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace ir_test;

void test_expressions() {
    const auto set_text = [](ir::IrModule& m, ir::ExprPtr text) {
        label_node(m).text = std::move(text);
    };
    const auto ref = [] { return ir::make_ref("state::n"); };
    expect(
        "every binary operator is accepted",
        [&](auto& m) {
            for (const char* op :
                 {"+", "-", "*", "/", "%", "==", "!=", "<", "<=", ">", ">=", "&&", "||"}) {
                list(m).root.props.emplace(std::string("p") + op,
                                           ir::make_binary(op, ref(), ref()));
            }
        },
        "");
    expect(
        "unknown binary operator",
        [&](auto& m) { set_text(m, ir::make_binary("**", ref(), ref())); }, kUnsupported);
    expect(
        "loose equality is not an IR operator",
        [&](auto& m) { set_text(m, ir::make_binary("===", ref(), ref())); }, kUnsupported);
    expect(
        "every unary operator is accepted",
        [&](auto& m) {
            for (const char* op : {"!", "-", "+"}) {
                list(m).root.props.emplace(std::string("u") + op, ir::make_unary(op, ref()));
            }
        },
        "");
    expect(
        "unknown unary operator", [&](auto& m) { set_text(m, ir::make_unary("~", ref())); },
        kUnsupported);
    expect(
        "every allowlisted function is accepted",
        [&](auto& m) {
            for (const char* fn : {"min", "max", "clamp", "abs", "floor", "ceil", "round", "toInt",
                                   "toFloat", "length", "formatNumber", "maxOf", "minOf"}) {
                std::vector<ir::ExprPtr> args;
                args.push_back(ref());
                list(m).root.props.emplace(std::string("f") + fn,
                                           ir::make_call(fn, std::move(args)));
            }
        },
        "");
    expect(
        "function off the allowlist", [&](auto& m) { set_text(m, ir::make_call("Math.sin", {})); },
        kUnsupported);
    expect(
        "maxOf needs one operand", [&](auto& m) { set_text(m, ir::make_call("maxOf", {})); },
        kMalformed);
    expect(
        "minOf needs one operand",
        [&](auto& m) {
            std::vector<ir::ExprPtr> args;
            args.push_back(ref());
            args.push_back(ref());
            set_text(m, ir::make_call("minOf", std::move(args)));
        },
        kMalformed);
    // Issue #1625: `list.sort(...)`. `default` binds nothing, `key` binds one name and `less` two.
    expect(
        "a default sort is accepted",
        [&](auto& m) {
            set_text(m, ir::make_list_sort(ir::make_ref("state::n"), "default", "", "", nullptr));
        },
        "");
    expect(
        "a key sort binds its item",
        [&](auto& m) {
            set_text(
                m, ir::make_list_sort(ir::make_ref("state::n"), "key", "x", "", ir::make_ref("x")));
        },
        "");
    expect(
        "a less sort binds both items",
        [&](auto& m) {
            set_text(
                m, ir::make_list_sort(ir::make_ref("state::n"), "less", "a", "b",
                                      ir::make_binary("<", ir::make_ref("a"), ir::make_ref("b"))));
        },
        "");
    expect(
        "an unknown sort mode",
        [&](auto& m) {
            set_text(m, ir::make_list_sort(ir::make_ref("state::n"), "middle", "a", "",
                                           ir::make_literal(true)));
        },
        kMalformed);
    expect(
        "a less sort without a second item",
        [&](auto& m) {
            set_text(m, ir::make_list_sort(ir::make_ref("state::n"), "less", "a", "",
                                           ir::make_literal(true)));
        },
        kMalformed);
    expect(
        "only a less sort binds a second item",
        [&](auto& m) {
            set_text(m, ir::make_list_sort(ir::make_ref("state::n"), "key", "a", "b",
                                           ir::make_ref("a")));
        },
        kMalformed);
    expect(
        "a sort mode decides its operand count",
        [&](auto& m) {
            set_text(m, ir::make_list_sort(ir::make_ref("state::n"), "default", "", "",
                                           ir::make_literal(true)));
        },
        kMalformed);
    // Issue #1884: `list.findIndex(item[, index] => <bool>)` binds the item and optional index.
    expect(
        "a one-parameter findIndex is accepted",
        [&](auto& m) {
            set_text(m, ir::make_list_find_index(ir::make_ref("state::n"), "x", "",
                                                 ir::make_literal(true)));
        },
        "");
    expect(
        "an indexed findIndex binds both names",
        [&](auto& m) {
            set_text(m, ir::make_list_find_index(
                            ir::make_ref("state::n"), "x", "i",
                            ir::make_binary("==", ir::make_ref("i"), ir::make_literal(1))));
        },
        "");
    expect(
        "a findIndex without an item name",
        [&](auto& m) {
            set_text(m, ir::make_list_find_index(ir::make_ref("state::n"), "", "",
                                                 ir::make_literal(true)));
        },
        kMalformed);
    expect(
        "a findIndex with a repeated index name",
        [&](auto& m) {
            set_text(m, ir::make_list_find_index(ir::make_ref("state::n"), "x", "x",
                                                 ir::make_literal(true)));
        },
        kMalformed);
    expect(
        "binary with one operand",
        [&](auto& m) {
            auto bad = ir::make_binary("+", ref(), ref());
            bad->operands.pop_back();
            set_text(m, std::move(bad));
        },
        kMalformed);
    expect(
        "binary with a missing operand",
        [&](auto& m) { set_text(m, ir::make_binary("+", ref(), nullptr)); }, kMalformed);
    expect(
        "conditional with two operands",
        [&](auto& m) {
            auto bad = ir::make_conditional(ref(), ref(), ref());
            bad->operands.pop_back();
            set_text(m, std::move(bad));
        },
        kMalformed);
    expect(
        "unary with two operands",
        [&](auto& m) {
            auto bad = ir::make_unary("!", ref());
            bad->operands.push_back(ref());
            set_text(m, std::move(bad));
        },
        kMalformed);
    expect(
        "template parts are checked",
        [&](auto& m) {
            std::vector<ir::TemplatePart> parts;
            parts.push_back(ir::text_part("a"));
            parts.push_back(ir::expr_part(ir::make_ref("state::gone")));
            set_text(m, ir::make_template(std::move(parts)));
        },
        kUnresolved);
    expect(
        "call arguments are checked",
        [&](auto& m) {
            std::vector<ir::ExprPtr> args;
            args.push_back(ir::make_ref("state::gone"));
            set_text(m, ir::make_call("abs", std::move(args)));
        },
        kUnresolved);
    expect(
        "prop expressions are checked",
        [&](auto& m) { row_node(m).props["label"] = ir::make_ref("zzz"); }, kUnresolved);
    expect(
        "style expressions are checked",
        [&](auto& m) { label_node(m).style["width"] = ir::make_ref("zzz"); }, kUnresolved);
    expect(
        "conditions are checked", [&](auto& m) { label_node(m).condition = ir::make_ref("zzz"); },
        kUnresolved);
    expect(
        "array elements are checked",
        [&](auto& m) {
            std::vector<ir::ExprPtr> items;
            items.push_back(ir::make_literal(std::int64_t{1}));
            items.push_back(ir::make_ref("state::gone"));
            set_text(m, ir::make_array(std::move(items)));
        },
        kUnresolved);
    expect(
        "an array initial of a list state validates",
        [&](auto& m) {
            std::vector<ir::ExprPtr> items;
            items.push_back(ir::make_literal(std::int64_t{1}));
            items.push_back(ir::make_literal(std::int64_t{2}));
            list(m).state[0].initial = ir::make_array(std::move(items));
        },
        "");
    expect("a null prop value", [&](auto& m) { label_node(m).props["x"] = nullptr; }, kMalformed);
    expect(
        "non-finite float literal",
        [&](auto& m) { set_text(m, ir::make_literal(std::numeric_limits<double>::infinity())); },
        "TESSERA_IR_LITERAL;");
}

void test_types() {
    for (const char* type :
         {"bool", "int", "float", "string", "color", "length", "node_ref", "list<int>",
          "optional<string>", "list<optional<int>>", "TextChangeEvent", "list<KeyEvent>"}) {
        expect(
            std::string("accepted type ") + type, [&](auto& m) { list(m).state[0].type = type; },
            "");
    }
    for (const char* type :
         {"", "list<", "list<>", "list<int", "optional<>>", "1x", "a b", "int[]", "list<a-b>"}) {
        expect(
            std::string("rejected type `") + type + "`",
            [&](auto& m) { list(m).state[0].type = type; }, kUnsupported);
    }
    // Section 2.2: the shape of a bare identifier is valid, but the name must be in the type table.
    // This replaces the old "any identifier is a record type" rule.
    for (const char* type : {"Row", "list<Row>", "optional<Row>"}) {
        expect(
            std::string("undeclared record name `") + type + "`",
            [&](auto& m) { list(m).state[0].type = type; }, kUnknownType);
    }
    expect("prop type", [](auto& m) { list(m).props[0].type = "x y"; }, kUnsupported);
    expect("environment type", [](auto& m) { list(m).environment[0].type = ""; }, kUnsupported);
    expect(
        "handler parameter type", [](auto& m) { list(m).handlers[0].params[0].type = "x y"; },
        kUnsupported);
    expect(
        "undeclared handler parameter record",
        [](auto& m) { list(m).handlers[0].params[0].type = "Payload"; }, kUnknownType);
    expect("undeclared prop record", [](auto& m) { list(m).props[0].type = "Size"; }, kUnknownType);
}

} // namespace

int main() {
    test_expressions();
    test_types();
    return finish("ir validate expression tests");
}
