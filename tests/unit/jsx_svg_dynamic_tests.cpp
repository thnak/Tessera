// SPDX-License-Identifier: MIT

// The `.map` and conditional children of the `<svg>` rewrite (svg_dynamic.cpp).

#include "jsx_svg_rewrite_util.hpp"

#include <string>
#include <string_view>

namespace {

using namespace jsx_test;
using jsx_svg_rewrite::rewrite;
using jsx_svg_rewrite::wrap;

constexpr std::string_view kSvg = "TESSERA_JSX_SUBSET_SVG";
constexpr std::string_view kFill =
    "style={{ position: \"absolute\", left: 0, top: 0, width: \"100%\", height: \"100%\" }}";
constexpr std::string_view kOpen = "<View style={{ position: \"relative\", width: 8, height: 8 }}>";

std::string svg(std::string_view children) {
    return "<svg viewBox=\"0 0 24 24\" width={8} height={8} stroke=\"red\" fill=\"none\">" +
           std::string(children) + "</svg>";
}

void same(const std::string& written, const std::string& stands_for, std::string_view message) {
    check_eq(rewrite(written).codes, "", std::string(message) + ": no diagnostic");
    check_eq(rewrite(written).dumped, dump_module(wrap(stands_for)), message);
}

void rejects(const std::string& written, std::string_view message) {
    check_eq(rewrite(written).codes, std::string(kSvg) + ";", message);
}

void test_mapped_path() {
    const std::string layer = " " + std::string(kFill) + " />";
    same(svg("{legs.map(leg => <path key={leg.id} className={leg.kind} d={leg.d} "
             "strokeDashoffset={leg.off} />)}"),
         std::string(kOpen) +
             "{legs.map(leg => <Path d={leg.d} viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"red\" "
             "strokeDashoffset={leg.off} key={leg.id} className={leg.kind}" +
             layer + ")}</View>",
         "a mapped path is a Path layer with its paint, dash and computed class");
    same(svg("<g stroke=\"blue\" transform=\"translate(1 2)\">{a.map((p, i) => <path key={i} "
             "d=\"M0 0\" />)}</g>"),
         std::string(kOpen) +
             "{a.map((p, i) => <Path d=\"M1 2\" viewBox=\"0 0 24 24\" fill=\"none\" "
             "stroke=\"blue\" key={i}" +
             layer + ")}</View>",
         "a group's paint and transform reach a literal shape in a list");
    same(svg("<path d=\"M1 1\" />{on && <path d=\"M2 2\" />}<path d=\"M3 3\" />"),
         std::string(kOpen) +
             "<Path d=\"M1 1\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"red\"" + layer +
             "{on && <Path d=\"M2 2\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"red\"" + layer +
             "}<Path d=\"M3 3\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"red\"" + layer +
             "</View>",
         "a conditional shape keeps its place between static runs");
}

void test_mapped_circle() {
    const std::string layer = " " + std::string(kFill) + " />";
    same(svg("{s.map(p => <circle key={p.id} cx={p.x} cy={4} r=\"10\" />)}"),
         std::string(kOpen) +
             "{s.map(p => <Path d={`M${p.x} ${4}m-10 0"
             "c0 -5.522847498 4.477152502 -10 10 -10c5.522847498 0 10 4.477152502 10 10"
             "c0 5.522847498 -4.477152502 10 -10 10c-5.522847498 0 -10 -4.477152502 -10 -10z`} "
             "viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"red\" key={p.id}" +
             layer + ")}</View>",
         "a computed circle writes four cubics at its centre");
}

void test_rejected() {
    rejects(svg("{legs}"), "a bare expression is not a shape");
    rejects(svg("{a.map(x => <g key={x}><path d=\"M0 0\" /></g>)}"), "a mapped group");
    rejects(svg("{a.map(x => <path key={x} d={x} transform=\"scale(2)\" />)}"),
            "a transform on a computed path");
    rejects(svg("{a.map(x => <circle key={x} cx={x} />)}"), "a mapped circle without r");
    rejects(svg("{a.map(x => <circle key={x} cx={4} r={x} />)}"), "a computed radius");
    rejects(svg("{a.map(x => <path key={x} d=\"M0 0\" stroke={x} />)}"), "a computed stroke");
    rejects("<svg viewBox=\"0 0 24 24\">{a.map(x => <path key={x} d={x} />)}</svg>",
            "a list needs a sized svg");
}

} // namespace

int main() {
    test_mapped_path();
    test_mapped_circle();
    test_rejected();
    return finish("jsx_svg_dynamic");
}
