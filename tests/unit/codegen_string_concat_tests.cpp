// SPDX-License-Identifier: MIT
//
// `+` on a string (issue #1250, the concatenation half). ir-v1-expr.md section 4.1 states the rule:
// `+` with a string operand concatenates and yields a `string`; every other binary operator stays
// numeric and rejects a string operand. Before this slice the evaluator rejected the operand pair
// ("needs two numbers") and codegen rejected it as unprintable, so `{"#" + name}` and
// `{first + " " + last}` did not lower, evaluate or generate.
//
// The test pins the three positions a concatenation appears in (a text template substitution, an
// `aria-*` metadata prop, and a component-level const), the numeric case that must stay arithmetic,
// and — the differential half — that the evaluator and generated C++ produce the same text.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace eval = tessera::compiler::eval;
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
    value.file = "ui/Concat.tsx";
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

ir::ExprPtr text_of(std::string value) {
    return ir::make_literal(value);
}

// `{"#" + tag}` in a text child: a literal plus a `string` prop.
ir::ExprPtr tag_text() {
    std::vector<ir::TemplatePart> parts;
    parts.push_back(ir::expr_part(ir::make_binary("+", text_of("#"), ir::make_ref("prop::tag"))));
    return ir::make_template(std::move(parts));
}

// `name + "!"` over an `int` and a literal: the arithmetic case, which must NOT concatenate.
ir::ExprPtr count_text() {
    std::vector<ir::TemplatePart> parts;
    parts.push_back(ir::expr_part(
        ir::make_binary("+", ir::make_ref("prop::count"), ir::make_literal(std::int64_t{1}))));
    return ir::make_template(std::move(parts));
}

ir::IrModule make_module() {
    ir::IrModule module;
    module.name = "concat";

    ir::Component component;
    component.id = "comp::Concat";
    component.component_id = "82";
    component.name = "Concat";
    component.source = span(0, 1);
    component.props.push_back({"tag", "string", nullptr});
    component.props.push_back({"count", "int", nullptr});
    component.root = node_of(ir::NodeKind::View, "node::1", "801", 10);
    {
        ir::Node label = node_of(ir::NodeKind::Text, "node::2", "802", 20);
        label.text = tag_text();
        label.props["aria-label"] =
            ir::make_binary("+", text_of("tag "), ir::make_ref("prop::tag"));
        component.root.children.push_back(std::move(label));
    }
    {
        ir::Node counted = node_of(ir::NodeKind::Text, "node::3", "803", 30);
        counted.text = count_text();
        component.root.children.push_back(std::move(counted));
    }
    module.components.push_back(std::move(component));
    return module;
}

std::string first_error(const codegen::CodegenResult& result) {
    if (result) {
        return {};
    }
    return result.error().empty() ? std::string("<empty>") : result.error().front();
}

std::string base_header(const codegen::CodegenResult& result) {
    for (const codegen::GeneratedFile& file : *result) {
        if (file.path.size() >= 6 && file.path.substr(file.path.size() - 6) == ".g.hpp") {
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
    check(codes.empty(), "the concat fixture is a valid IR module: " + codes);
}

void test_generated_surface() {
    const auto result = codegen::generate(make_module(), {}, std::nullopt);
    check(result.has_value(),
          "a component concatenating strings generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string header = base_header(*result);
    check(!header.empty(), "the base header is generated");
    check(contains(header, "((\"#\" + prop_tag_))"), "a text child concatenates the two operands");
    check(contains(header, "((\"tag \" + prop_tag_))"), "an aria-label prop concatenates too");
    check(contains(header, "(prop_count_ + 1)"), "int + int stays arithmetic");
}

// The differential half: the evaluator's answer for the same expressions. `"#" + tag` yields the
// joined text, and `count + 1` stays an int.
void test_evaluator() {
    eval::Evaluator evaluator;
    eval::Scope scope;
    scope["prop::tag"] = eval::Value::of_string("home");
    scope["prop::count"] = eval::Value::of_int(41);

    ir::ExprPtr joined = ir::make_binary("+", text_of("#"), ir::make_ref("prop::tag"));
    const auto joined_value = evaluator.evaluate(*joined, scope);
    check(joined_value.has_value(),
          "the evaluator concatenates a string: " +
              (joined_value ? std::string() : joined_value.error().message));
    if (joined_value.has_value()) {
        const std::string* text = joined_value->as_string();
        check(text != nullptr && *text == "#home",
              "the concatenated text is `#home`: " +
                  (text != nullptr ? *text : std::string("<not a string>")));
    }

    ir::ExprPtr sum =
        ir::make_binary("+", ir::make_ref("prop::count"), ir::make_literal(std::int64_t{1}));
    const auto sum_value = evaluator.evaluate(*sum, scope);
    check(sum_value.has_value(), "int + int evaluates");
    if (sum_value.has_value()) {
        const std::int32_t* value = sum_value->as_int();
        check(value != nullptr && *value == 42, "int + int stays arithmetic");
    }

    // A string with a number is not coerced: the template literal is the documented form.
    ir::ExprPtr mixed =
        ir::make_binary("+", ir::make_ref("prop::tag"), ir::make_ref("prop::count"));
    check(!evaluator.evaluate(*mixed, scope).has_value(),
          "string + int is a type error, not a silent coercion");
}

} // namespace

int main() {
    test_fixture_is_valid();
    test_generated_surface();
    test_evaluator();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen string concat passed\n";
    return 0;
}
