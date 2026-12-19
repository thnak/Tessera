// SPDX-License-Identifier: MIT
//
// Build-time tool of the `svg_elements_golden` lavapipe test (issue #1159): it compiles one TSX
// sheet whose every cell is a lowercase `<svg>` using one supported element (path, rect, circle,
// ellipse, line, polyline, polygon, g with transform/opacity, an svg of two paints, a
// `<defs>`/`<use>` pair, linear and radial gradients, a `<text>` label, and a stroke gradient)
// through the real front end (parse, shim pass -> svg rewrite, analyse, lower, generate) and writes
// `SvgSheet.g.hpp` plus `svg_sheet_vector_assets.hpp` into argv[1].
// The golden test compiles the generated component and paints it through the vector stack.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

constexpr const char* kSource =
    "export function SvgSheet() {\n"
    "  return (\n"
    "    <View className=\"sheet\">\n"
    // 1 path: triangle.
    "      <svg className=\"cell\" viewBox=\"0 0 24 24\" width={24} height={24}>\n"
    "        <path d=\"M4 4L20 4L20 20Z\" fill=\"#e04040\" />\n"
    "      </svg>\n"
    // 2 rect: rounded rectangle.
    "      <svg className=\"cell\" viewBox=\"0 0 24 24\" width={24} height={24}>\n"
    "        <rect x=\"4\" y=\"4\" width=\"16\" height=\"16\" rx=\"3\" fill=\"#40a060\" />\n"
    "      </svg>\n"
    // 3 circle.
    "      <svg className=\"cell\" viewBox=\"0 0 24 24\" width={24} height={24}>\n"
    "        <circle cx=\"12\" cy=\"12\" r=\"8\" fill=\"#4070e0\" />\n"
    "      </svg>\n"
    // 4 ellipse.
    "      <svg className=\"cell\" viewBox=\"0 0 24 24\" width={24} height={24}>\n"
    "        <ellipse cx=\"12\" cy=\"12\" rx=\"9\" ry=\"5\" fill=\"#e0a020\" />\n"
    "      </svg>\n"
    // 5 line: stroked diagonal.
    "      <svg className=\"cell\" viewBox=\"0 0 24 24\" width={24} height={24}>\n"
    "        <line x1=\"4\" y1=\"4\" x2=\"20\" y2=\"20\" stroke=\"#8040c0\" strokeWidth={3} "
    "strokeLinecap=\"round\" />\n"
    "      </svg>\n"
    // 6 polyline: stroked open polyline.
    "      <svg className=\"cell\" viewBox=\"0 0 24 24\" width={24} height={24}>\n"
    "        <polyline points=\"4,18 12,5 20,18\" fill=\"none\" stroke=\"#208080\" "
    "strokeWidth={3} strokeLinejoin=\"round\" />\n"
    "      </svg>\n"
    // 7 polygon: filled triangle.
    "      <svg className=\"cell\" viewBox=\"0 0 24 24\" width={24} height={24}>\n"
    "        <polygon points=\"12,4 20,20 4,20\" fill=\"#c04080\" />\n"
    "      </svg>\n"
    // 8 g: transform baked and opacity on the Path.
    "      <svg className=\"cell\" viewBox=\"0 0 24 24\" width={24} height={24} opacity={0.7}>\n"
    "        <g transform=\"translate(4 1) rotate(15 12 12)\">\n"
    "          <rect x=\"6\" y=\"4\" width=\"12\" height=\"16\" fill=\"#303030\" />\n"
    "        </g>\n"
    "      </svg>\n"
    // 9 multi-paint: the svg becomes a View of two Path layers.
    "      <svg className=\"cell\" viewBox=\"0 0 24 24\" width={24} height={24}>\n"
    "        <rect x=\"2\" y=\"2\" width=\"12\" height=\"20\" fill=\"#e04040\" />\n"
    "        <circle cx=\"15\" cy=\"14\" r=\"7\" fill=\"#4070e0\" />\n"
    "      </svg>\n"
    // 10 defs/use: two uses of one definition with different paint.
    "      <svg className=\"cell\" viewBox=\"0 0 24 24\" width={24} height={24}>\n"
    "        <defs><path id=\"tri\" d=\"M3 20L12 4L21 20Z\" /></defs>\n"
    "        <use href=\"#tri\" fill=\"#40a060\" />\n"
    "        <use href=\"#tri\" fill=\"#4070e0\" transform=\"translate(3 4) scale(0.6)\" />\n"
    "      </svg>\n"
    // 11 linearGradient fill in objectBoundingBox coordinates.
    "      <svg className=\"cell\" viewBox=\"0 0 24 24\" width={24} height={24}>\n"
    "        <defs><linearGradient id=\"g\" x1=\"0\" y1=\"0\" x2=\"1\" y2=\"0\">\n"
    "          <stop offset=\"0\" stopColor=\"#e04040\" />\n"
    "          <stop offset=\"1\" stopColor=\"#4070e0\" />\n"
    "        </linearGradient></defs>\n"
    "        <rect x=\"4\" y=\"4\" width=\"16\" height=\"16\" fill=\"url(#g)\" />\n"
    "      </svg>\n"
    // 12 radialGradient fill in userSpaceOnUse coordinates.
    "      <svg className=\"cell\" viewBox=\"0 0 24 24\" width={24} height={24}>\n"
    "        <defs><radialGradient id=\"r\" gradientUnits=\"userSpaceOnUse\" cx=\"10\" cy=\"10\" "
    "r=\"10\">\n"
    "          <stop offset=\"0\" stopColor=\"#e0e040\" />\n"
    "          <stop offset=\"1\" stopColor=\"#40a060\" />\n"
    "        </radialGradient></defs>\n"
    "        <circle cx=\"12\" cy=\"12\" r=\"9\" fill=\"url(#r)\" />\n"
    "      </svg>\n"
    // 13 text: a positioned host Text with SVG's baseline mapped through baselineOffset.
    "      <svg className=\"cell\" viewBox=\"0 0 24 24\" width={24} height={24}>\n"
    "        <text x=\"4\" y=\"16\" fontSize=\"14\" fill=\"#102030\">A</text>\n"
    "      </svg>\n"
    // 14 stroke gradient in userSpaceOnUse coordinates.
    "      <svg className=\"cell\" viewBox=\"0 0 24 24\" width={24} height={24}>\n"
    "        <defs><linearGradient id=\"s\" gradientUnits=\"userSpaceOnUse\" x1=\"4\" y1=\"4\" "
    "x2=\"20\" y2=\"20\">\n"
    "          <stop offset=\"0\" stopColor=\"#e04040\" />\n"
    "          <stop offset=\"1\" stopColor=\"#4070e0\" />\n"
    "        </linearGradient></defs>\n"
    "        <rect x=\"4\" y=\"4\" width=\"16\" height=\"16\" fill=\"none\" "
    "stroke=\"url(#s)\" strokeWidth={3} />\n"
    "      </svg>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_svg_tsx_emit <out-dir>\n";
        return 2;
    }
    const std::string text = kSource;
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    if (!parsed.ok()) {
        tessera::testing::err() << "the svg sheet fixture does not parse\n";
        return 1;
    }
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
        if (diagnostic.severity == jsx::Severity::Error) {
            tessera::testing::err()
                << "shim: " << diagnostic.code << ": " << diagnostic.message << "\n";
            return 1;
        }
    }
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
    if (analyzed.has_errors()) {
        tessera::testing::err() << "analysis: " << analyzed.diagnostics.front().code << ": "
                                << analyzed.diagnostics.front().message << "\n";
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/SvgSheet.tsx", parsed.root.get(), &analyzed, &map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "svg_sheet");
    if (!lowered) {
        tessera::testing::err() << "lowering: " << lowered.error().front().code << ": "
                                << lowered.error().front().message << "\n";
        return 1;
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    module.types = std::move(lowered->types);
    module.stores = std::move(lowered->stores);
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    if (!generated) {
        tessera::testing::err() << "codegen: " << generated.error().front() << "\n";
        return 1;
    }
    for (const codegen::GeneratedFile& file : *generated) {
        tessera::detail::write_if_changed(std::filesystem::path(argv[1]) / file.path, file.text);
    }
    return 0;
}
