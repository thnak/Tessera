// SPDX-License-Identifier: MIT
//
// `length(x)` in generated C++ (issue #1250). The IR specification defines it for both receivers
// (docs/specs/ir-v1-expr.md section 4.2): a string's count of Unicode code points and a list's
// element count, both as an `int`. Codegen used to reject the call outright ("needs the
// string/format runtime, deferred"), and the text type inference mistyped its result as a string,
// so `{`${length(x)}`` and `length(x) === 0` failed to generate.
//
// The test pins three things: the emitted call is `tessera::ui::length_of` over the receiver, the
// header walk admits `list_ops.hpp` for it, and the value types as an `int` (so a comparison and a
// template substitution both generate). The two forms share one definition in `list_ops.hpp`, which
// the evaluator implements the same way, so the differential check compares the helper's answers
// with the evaluator's for the same inputs.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/list_ops.hpp"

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
    value.file = "ui/Length.tsx";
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

// `{`${length(name)} chars`}` and `{length(rows) === 0 && <Text>No rows</Text>}`: one string
// receiver (`prop::name`) and one list receiver (`prop::rows`), each in a position that only
// generates if `length` types as an `int`.
ir::IrModule make_module() {
    ir::IrModule module;
    module.name = "length";

    ir::Component component;
    component.id = "comp::Length";
    component.component_id = "81";
    component.name = "Length";
    component.source = span(0, 1);
    component.props.push_back({"name", "string", nullptr});
    component.props.push_back({"rows", "list<string>", nullptr});
    component.root = node_of(ir::NodeKind::View, "node::1", "701", 10);

    ir::Node counted = node_of(ir::NodeKind::Text, "node::2", "702", 20);
    {
        std::vector<ir::TemplatePart> parts;
        std::vector<ir::ExprPtr> args;
        args.push_back(ir::make_ref("prop::name"));
        parts.push_back(ir::expr_part(ir::make_call("length", std::move(args))));
        parts.push_back(ir::text_part(" chars"));
        counted.text = ir::make_template(std::move(parts));
    }
    component.root.children.push_back(std::move(counted));

    ir::Node empty = node_of(ir::NodeKind::Text, "node::3", "703", 30);
    {
        std::vector<ir::ExprPtr> args;
        args.push_back(ir::make_ref("prop::rows"));
        empty.condition = ir::make_binary("==", ir::make_call("length", std::move(args)),
                                          ir::make_literal(std::int64_t{0}));
    }
    empty.text = ir::make_literal(std::string("No rows"));
    component.root.children.push_back(std::move(empty));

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
    check(codes.empty(), "the length fixture is a valid IR module: " + codes);
}

void test_generated_surface() {
    const auto result = codegen::generate(make_module(), {}, std::nullopt);
    check(result.has_value(), "a component calling `length` generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string header = base_header(*result);
    check(!header.empty(), "the base header is generated");
    check(contains(header, "tessera::ui::length_of(prop_name_)"),
          "a string receiver counts through `length_of`");
    check(contains(header, "tessera::ui::length_of(prop_rows_)"),
          "a list receiver counts through `length_of` too");
    check(contains(header, "#include \"tessera/ui/scene/list_ops.hpp\""),
          "the helper header is included for `length`");
    check(contains(header, "(tessera::ui::length_of(prop_rows_) == 0)"),
          "the result types as an int, so the comparison compiles");
}

// The differential half: the helper the generated code calls and the IR evaluator must agree for
// the same strings, including multi-byte text (code points, not bytes) and a list.
void test_matches_evaluator() {
    const std::string cases[] = {"", "a", "abc", "héllo", "汉字", "e\xCC\x81", "🎉🎉"};
    for (const std::string& text : cases) {
        const std::int32_t generated = tessera::ui::length_of(text);
        std::vector<ir::ExprPtr> args;
        args.push_back(ir::make_literal(text));
        ir::ExprPtr call = ir::make_call("length", std::move(args));
        eval::Evaluator evaluator;
        const auto evaluated = evaluator.evaluate(*call, {});
        check(evaluated.has_value(), "the evaluator counts " + text);
        if (!evaluated.has_value()) {
            continue;
        }
        const std::int32_t* count = evaluated->as_int();
        check(count != nullptr, "the evaluator's `length` is an int for " + text);
        if (count != nullptr) {
            check(*count == generated, "generated and evaluated count agree for \"" + text +
                                           "\": " + std::to_string(generated) + " vs " +
                                           std::to_string(*count));
        }
    }
    const std::vector<std::string> rows = {"a", "b", "c"};
    check(tessera::ui::length_of(rows) == 3, "a list counts its elements");
}

} // namespace

int main() {
    test_fixture_is_valid();
    test_generated_surface();
    test_matches_evaluator();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen length passed\n";
    return 0;
}
