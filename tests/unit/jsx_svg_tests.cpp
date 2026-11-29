// SPDX-License-Identifier: MIT
//
// The `svg` and `picture` rewrite of the front end (ADR-059 group F, issue #545): an `<svg>` of
// basic shapes folds into one `Path`, a feature a `Path` cannot carry is a diagnostic that names
// it, and `<picture>` keeps its `<img>`. Each rewrite is checked as "becomes the module of the
// form it stands for", and each rejection carries its stable code.

#include "jsx_test_util.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"

#include <string>
#include <string_view>

namespace {

using namespace jsx_test;
using namespace tessera::compiler::jsx;

std::string wrap(std::string_view body) {
    return "export function Icon() {\n  return " + std::string(body) + ";\n}\n";
}

struct Rewritten {
    std::string dumped;
    std::string codes;
    std::string suggestion;
};

Rewritten rewrite(std::string_view body) {
    const std::string source = wrap(body);
    auto parsed = parse_module(source);
    Rewritten out;
    if (parsed.root == nullptr) {
        out.dumped = "<null>";
        return out;
    }
    const SourceMap map(source);
    DiagnosticSink sink(map, Limits{});
    expand_shims(*parsed.root, sink);
    out.dumped = dump(*parsed.root);
    for (const Diagnostic& diagnostic : sink.diagnostics()) {
        out.codes += std::string(diagnostic.code) + ";";
        out.suggestion = diagnostic.suggestion;
    }
    return out;
}

void same(std::string_view written, std::string_view stands_for, std::string_view message) {
    check_eq(rewrite(written).dumped, dump_module(wrap(stands_for)), message);
    check_eq(rewrite(written).codes, "", std::string(message) + ": no diagnostic");
}

void rejects(std::string_view written, std::string_view code, std::string_view message) {
    const Rewritten out = rewrite(written);
    check_eq(out.codes, std::string(code) + ";", message);
    check(!out.suggestion.empty(), std::string(message) + ": carries the fix");
}

constexpr std::string_view kSvg = "TESSERA_JSX_SUBSET_SVG";

void test_shapes() {
    same("<svg viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" strokeWidth={2} "
         "width={24} "
         "height={24} className=\"icon\"><path d=\"M4 4h16\" /></svg>",
         "<Path d=\"M4 4h16\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" "
         "strokeWidth={2} "
         "className=\"icon\" style={{ width: 24, height: 24 }} />",
         "one path with the paint of the svg becomes a Path");
    same("<svg viewBox=\"0 0 8 8\" strokeWidth=\"3\" strokeLinecap=\"round\"><path d=\"M1 1L7 7\" "
         "/></svg>",
         "<Path d=\"M1 1L7 7\" viewBox=\"0 0 8 8\" fill=\"#000000\" strokeWidth={3} "
         "strokeLinecap=\"round\" />",
         "a numeric string stroke width and the default black fill");
    same("<svg viewBox=\"0 0 24 24\"><circle cx=\"12\" cy=\"12\" r=\"3\" /></svg>",
         "<Path d=\"M9 12A3 3 0 1 0 15 12A3 3 0 1 0 9 12Z\" viewBox=\"0 0 24 24\" fill=\"#000000\" "
         "/>",
         "a circle is two arcs");
    same("<svg viewBox=\"0 0 24 24\"><rect x=\"1\" y=\"2\" width={3} height={4} /></svg>",
         "<Path d=\"M1 2H4V6H1Z\" viewBox=\"0 0 24 24\" fill=\"#000000\" />",
         "a rect is four edges");
    same("<svg viewBox=\"0 0 24 24\"><rect width=\"10\" height=\"10\" rx=\"2\" /></svg>",
         "<Path d=\"M2 0H8A2 2 0 0 1 10 2V8A2 2 0 0 1 8 10H2A2 2 0 0 1 0 8V2A2 2 0 0 1 2 0Z\" "
         "viewBox=\"0 0 24 24\" fill=\"#000000\" />",
         "a rounded rect takes ry from rx");
    same("<svg viewBox=\"0 0 24 24\"><ellipse cx=\"5\" cy=\"5\" rx=\"4\" ry=\"2\" /></svg>",
         "<Path d=\"M1 5A4 2 0 1 0 9 5A4 2 0 1 0 1 5Z\" viewBox=\"0 0 24 24\" fill=\"#000000\" />",
         "an ellipse");
    same("<svg viewBox=\"0 0 24 24\"><line x1=\"1\" y1=\"2\" x2=\"3\" y2=\"4\" /></svg>",
         "<Path d=\"M1 2L3 4\" viewBox=\"0 0 24 24\" fill=\"#000000\" />", "a line");
    same("<svg viewBox=\"0 0 24 24\"><polyline points=\"1,2 3,4 5,6\" /></svg>",
         "<Path d=\"M1 2L3 4L5 6\" viewBox=\"0 0 24 24\" fill=\"#000000\" />", "a polyline");
    same("<svg viewBox=\"0 0 24 24\"><polygon points=\"0 0 4 0 4 4\" /></svg>",
         "<Path d=\"M0 0L4 0L4 4Z\" viewBox=\"0 0 24 24\" fill=\"#000000\" />", "a polygon closes");
}

void test_groups() {
    same("<svg viewBox=\"0 0 24 24\" stroke=\"red\"><g fill=\"none\"><path d=\"M0 0h1\" />"
         "<path d=\"M2 2h1\" /></g></svg>",
         "<Path d=\"M0 0h1 M2 2h1\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"red\" />",
         "a group passes its paint down and shapes with one paint merge into one path");
    same("<svg viewBox=\"0 0 24 24\"><path fill=\"red\" d=\"M0 0h1\" /></svg>",
         "<Path d=\"M0 0h1\" viewBox=\"0 0 24 24\" fill=\"red\" />", "a shape's own paint wins");
    rejects(
        "<svg viewBox=\"0 0 24 24\"><path d=\"M0 0h1\" fill=\"red\" /><path d=\"M2 2h1\" /></svg>",
        kSvg, "shapes of several paints need a size to lay the layers out");
    same("<svg viewBox=\"0 0 24 24\">{/* the glyph */}<path d=\"M0 0h1\" /></svg>",
         "<Path d=\"M0 0h1\" viewBox=\"0 0 24 24\" fill=\"#000000\" />",
         "a comment child is nothing");
    same("<div>{ok && <svg viewBox=\"0 0 8 8\"><path d=\"M0 0h1\" /></svg>}</div>",
         "<div>{ok && <Path d=\"M0 0h1\" viewBox=\"0 0 8 8\" fill=\"#000000\" />}</div>",
         "an svg inside a conditional is rewritten too");
}

constexpr std::string_view kFillBox =
    "style={{ position: \"absolute\", left: 0, top: 0, width: \"100%\", height: \"100%\" }}";

void test_multi_paint() {
    const std::string layers = "<Path d=\"M0 0h1\" viewBox=\"0 0 24 24\" fill=\"red\" " +
                               std::string(kFillBox) +
                               " /><Path d=\"M2 2h1\" viewBox=\"0 0 24 24\" fill=\"#000000\" " +
                               std::string(kFillBox) + " />";
    same("<svg viewBox=\"0 0 24 24\" width={24} height={24}><path d=\"M0 0h1\" fill=\"red\" />"
         "<path d=\"M2 2h1\" /></svg>",
         "<View style={{ width: 24, height: 24 }}>" + layers + "</View>",
         "two paints become a View of two Path layers");
    same("<svg viewBox=\"0 0 24 24\" className=\"icon\"><path d=\"M0 0h1\" fill=\"red\" />"
         "<path d=\"M2 2h1\" /></svg>",
         "<View className=\"icon\">" + layers + "</View>", "a className sizes the view");
    same("<svg viewBox=\"0 0 24 24\" width={8} height={8}><path d=\"M0 0h1\" fill=\"red\" />"
         "<path d=\"M1 0h1\" fill=\"red\" /><path d=\"M2 2h1\" /></svg>",
         "<View style={{ width: 8, height: 8 }}><Path d=\"M0 0h1 M1 0h1\" viewBox=\"0 0 24 24\" "
         "fill=\"red\" " +
             std::string(kFillBox) +
             " /><Path d=\"M2 2h1\" viewBox=\"0 0 24 24\" "
             "fill=\"#000000\" " +
             std::string(kFillBox) + " /></View>",
         "a run of one paint shares a layer");
    same("<svg viewBox=\"0 0 24 24\" width={8} height={8}><path d=\"M0 0h1\" fill=\"red\" />"
         "<path d=\"M2 2h1\" /><path d=\"M4 4h1\" fill=\"red\" /></svg>",
         "<View style={{ width: 8, height: 8 }}>"
         "<Path d=\"M0 0h1\" viewBox=\"0 0 24 24\" fill=\"red\" " +
             std::string(kFillBox) +
             " />"
             "<Path d=\"M2 2h1\" viewBox=\"0 0 24 24\" fill=\"#000000\" " +
             std::string(kFillBox) +
             " />"
             "<Path d=\"M4 4h1\" viewBox=\"0 0 24 24\" fill=\"red\" " +
             std::string(kFillBox) + " /></View>",
         "paint order is stacking order, so a repeated paint is a new layer");
}

void test_rejections() {
    rejects("<svg viewBox=\"0 0 24 24\"><path d=\"M0 0\" transform=\"rotate(5)\" /></svg>", kSvg,
            "transform is named");
    rejects("<svg viewBox=\"0 0 24 24\" opacity=\"0.5\"><path d=\"M0 0\" /></svg>", kSvg,
            "opacity on the svg is named");
    rejects("<svg viewBox=\"0 0 24 24\"><text>hi</text></svg>", kSvg, "text is not a shape");
    rejects("<svg viewBox=\"0 0 24 24\"><defs /><path d=\"M0 0\" /></svg>", kSvg,
            "defs is not a shape");
    rejects("<svg viewBox=\"0 0 24 24\"><use href=\"#a\" /></svg>", kSvg, "use is not a shape");
    rejects("<svg><path d=\"M0 0\" /></svg>", kSvg, "viewBox is required");
    rejects("<svg viewBox=\"0 0 24\"><path d=\"M0 0\" /></svg>", kSvg,
            "viewBox needs four numbers");
    rejects("<svg viewBox=\"0 0 24 24\"><path d={shape} /></svg>", kSvg, "d must be a literal");
    rejects("<svg viewBox=\"0 0 24 24\" fill=\"url(#g)\"><path d=\"M0 0\" /></svg>", kSvg,
            "a gradient fill is rejected");
    rejects("<svg viewBox=\"0 0 24 24\"><circle r=\"50%\" /></svg>", kSvg,
            "a percentage is not a number");
    rejects("<svg viewBox=\"0 0 24 24\"><rect height=\"3\" /></svg>", kSvg,
            "a rect needs its width");
    rejects("<svg viewBox=\"0 0 24 24\" />", kSvg, "an svg with no shape");
    rejects("<svg viewBox=\"0 0 24 24\" width={8} style={{ margin: 1 }}><path d=\"M0 0\" /></svg>",
            kSvg, "width with a style object is ambiguous");
    rejects("<svg viewBox=\"0 0 24 24\" {...rest}><path d=\"M0 0\" /></svg>", kSvg,
            "a spread is rejected");
}

void test_picture() {
    const Rewritten out = rewrite("<picture><source srcSet=\"a.webp\" type=\"image/webp\" /><img "
                                  "src=\"a.png\" alt=\"x\" /></picture>");
    check_eq(out.dumped, dump_module(wrap("<img src=\"a.png\" alt=\"x\" />")),
             "a picture keeps its img");
    check_eq(out.codes, "TESSERA_JSX_PICTURE_SOURCE;", "dropping a source is a warning");
    check_eq(rewrite("<picture><img src=\"a.png\" alt=\"x\" /></picture>").codes, "",
             "a picture with no source drops nothing");
    rejects("<picture><source srcSet=\"a.webp\" /></picture>", kSvg, "a picture needs an img");
    rejects("<picture><div /><img src=\"a\" alt=\"\" /></picture>", kSvg,
            "a picture holds only source and img");
}

} // namespace

int main() {
    test_shapes();
    test_groups();
    test_multi_paint();
    test_rejections();
    test_picture();
    return finish("jsx svg tests");
}
