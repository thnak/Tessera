// SPDX-License-Identifier: MIT

// A TextArea's `rows`/`wrap` reach the generated base (issue #1252): rows becomes an inline
// min-height in em applied once at wiring, and wrap rides every PaintData rebuild. Split from
// `codegen_dynamic_tests` when that file reached the 500-line limit.

#include "codegen_dynamic_module.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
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

using tessera::test::codegen_dynamic::integer;
using tessera::test::codegen_dynamic::leaf;
using tessera::test::codegen_dynamic::make_dynamic_module;

codegen::CodegenResult generate_base(const ir::IrModule& module) {
    return codegen::generate(module, {}, std::nullopt);
}

// One TextArea under the dynamic fixture root, carrying a literal value plus the props the
// caller adds. `ir::ExprPtr` is move-only, so each case builds its node inline.
codegen::CodegenResult area_with(ir::Node field) {
    field.props.emplace("value", ir::make_literal(std::string("hi")));
    ir::IrModule module = make_dynamic_module();
    module.components[0].root.children.push_back(std::move(field));
    return generate_base(module);
}

ir::Node area_node() {
    return leaf(ir::NodeKind::TextArea, "node::40", "40");
}

bool has(const codegen::CodegenResult& result, std::string_view needle) {
    if (!result) {
        return false;
    }
    for (const codegen::GeneratedFile& file : *result) {
        if (file.text.find(needle) != std::string::npos) {
            return true;
        }
    }
    return false;
}

} // namespace

int main() {
    {
        ir::Node field = area_node();
        field.props.emplace("rows", integer(4));
        check(has(area_with(std::move(field)), "std::max<std::int64_t>(4, 1)"),
              "rows=4 reaches the inline min-height");
    }
    {
        ir::Node field = area_node();
        field.props.emplace("rows", ir::make_ref("state::count"));
        check(has(area_with(std::move(field)), "max<std::int64_t>"),
              "a state-driven rows is clamped at wiring");
    }
    {
        ir::Node field = area_node();
        field.props.emplace("wrap", ir::make_literal(std::string("word")));
        check(has(area_with(std::move(field)), ".wrap = tessera::ui::PaintWrap::Wrap;"),
              "wrap=word opts the payload into soft wrap");
    }
    {
        ir::Node field = area_node();
        field.props.emplace("wrap", ir::make_literal(std::string("none")));
        check(has(area_with(std::move(field)), ".wrap = tessera::ui::PaintWrap::NoWrap;"),
              "wrap=none reaches the static PaintData");
    }
    // Absent props emit nothing: a plain TextArea keeps its class-sized box.
    {
        const codegen::CodegenResult plain = area_with(area_node());
        check(!has(plain, "min-height") && !has(plain, "PaintWrap"),
              "a TextArea without rows/wrap emits neither");
    }
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "textarea field codegen tests passed\n";
    return 0;
}
