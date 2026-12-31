// SPDX-License-Identifier: MIT
//
// The `svg` and `picture` rewrite of the front end (ADR-059 group F, issue #545): an `<svg>` of
// basic shapes folds into one `Path`, a feature a `Path` cannot carry is a diagnostic that names
// it, and `<picture>` keeps its `<img>`. A `<Form>`'s object-literal `initial` is checked the same
// way. Each rewrite is checked as "becomes the module of the form it stands for", and each
// rejection carries its stable code.

#include "jsx_test_util.hpp"
#include "lowering_module_test_util.hpp"
#include "tessera/compiler/html_approximations.hpp"
#include "tessera/compiler/ir/ir_json.hpp"
#include "tessera/compiler/ir/node_kind_traits.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"

#include <string>
#include <string_view>
#include <variant>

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
    std::string message;
    bool error = false;
};

Rewritten rewrite(std::string_view body, std::string_view image_target = {}) {
    const std::string source = wrap(body);
    auto parsed = parse_module(source);
    Rewritten out;
    if (parsed.root == nullptr) {
        out.dumped = "<null>";
        return out;
    }
    const SourceMap map(source);
    DiagnosticSink sink(map, Limits{});
    if (image_target.empty()) {
        expand_shims(*parsed.root, sink);
    } else {
        FrontEndOptions options;
        options.image_target = std::string(image_target);
        (void)expand_custom_hooks(*parsed.root, map, options, sink);
    }
    out.dumped = dump(*parsed.root);
    for (const Diagnostic& diagnostic : sink.diagnostics()) {
        out.codes += std::string(diagnostic.code) + ";";
        out.suggestion = diagnostic.suggestion;
        out.message = diagnostic.message;
        out.error = out.error || diagnostic.severity == Severity::Error;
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

// Issue #1159: opacity attributes ride the paint map into the Path, and a transform is baked
// into the path data (the leaf never carries one).
void test_opacity_and_transform() {
    same("<svg viewBox=\"0 0 24 24\" opacity={0.5}><path d=\"M0 0h1\" /></svg>",
         "<Path d=\"M0 0h1\" viewBox=\"0 0 24 24\" fill=\"#000000\" opacity={0.5} />",
         "opacity on the svg reaches the Path as a number");
    same("<svg viewBox=\"0 0 24 24\"><path d=\"M0 0h1\" fillOpacity={0.25} stroke=\"red\" "
         "strokeOpacity=\"0.75\" /></svg>",
         "<Path d=\"M0 0h1\" viewBox=\"0 0 24 24\" fill=\"#000000\" stroke=\"red\" "
         "fillOpacity={0.25} strokeOpacity={0.75} />",
         "fill/stroke opacity are per-paint numbers");
    same("<svg viewBox=\"0 0 24 24\"><g opacity={0.5}><path d=\"M0 0h1\" /></g></svg>",
         "<Path d=\"M0 0h1\" viewBox=\"0 0 24 24\" fill=\"#000000\" opacity={0.5} />",
         "a group passes opacity down");
    same("<svg viewBox=\"0 0 24 24\"><path d=\"M1 2L3 4\" transform=\"translate(10 20)\" /></svg>",
         "<Path d=\"M11 22L13 24\" viewBox=\"0 0 24 24\" fill=\"#000000\" />",
         "a translate bakes into the path data");
    same("<svg viewBox=\"0 0 24 24\"><path d=\"M1 1h2v3z\" transform=\"scale(2)\" /></svg>",
         "<Path d=\"M2 2L6 2L6 8Z\" viewBox=\"0 0 24 24\" fill=\"#000000\" />",
         "a scale bakes relative commands to absolute");
    same("<svg viewBox=\"0 0 24 24\" transform=\"translate(1 1)\">"
         "<g transform=\"scale(2)\"><path d=\"M1 1L2 2\" /></g></svg>",
         "<Path d=\"M3 3L5 5\" viewBox=\"0 0 24 24\" fill=\"#000000\" />",
         "svg and group transforms compose around the shape's own");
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
         "<View style={{ position: \"relative\", width: 24, height: 24 }}>" + layers + "</View>",
         "two paints become a View of two Path layers");
    same("<svg viewBox=\"0 0 24 24\" className=\"icon\"><path d=\"M0 0h1\" fill=\"red\" />"
         "<path d=\"M2 2h1\" /></svg>",
         "<View className=\"icon\" style={{ position: \"relative\" }}>" + layers + "</View>",
         "a className sizes the view");
    same("<svg viewBox=\"0 0 24 24\" width={8} height={8}><path d=\"M0 0h1\" fill=\"red\" />"
         "<path d=\"M1 0h1\" fill=\"red\" /><path d=\"M2 2h1\" /></svg>",
         "<View style={{ position: \"relative\", width: 8, height: 8 }}><Path d=\"M0 0h1 M1 0h1\" "
         "viewBox=\"0 0 24 24\" "
         "fill=\"red\" " +
             std::string(kFillBox) +
             " /><Path d=\"M2 2h1\" viewBox=\"0 0 24 24\" "
             "fill=\"#000000\" " +
             std::string(kFillBox) + " /></View>",
         "a run of one paint shares a layer");
    same("<svg viewBox=\"0 0 24 24\" width={8} height={8}><path d=\"M0 0h1\" fill=\"red\" />"
         "<path d=\"M2 2h1\" /><path d=\"M4 4h1\" fill=\"red\" /></svg>",
         "<View style={{ position: \"relative\", width: 8, height: 8 }}>"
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
    rejects("<svg viewBox=\"0 0 24 24\"><path d=\"M0 0\" transform=\"bogus(5)\" /></svg>", kSvg,
            "a malformed transform is named");
    rejects("<svg viewBox=\"0 0 24 24\"><path d=\"M0 0\" opacity=\"half\" /></svg>", kSvg,
            "a non-numeric opacity is named");
    rejects("<svg viewBox=\"0 0 24 24\"><text>hi</text></svg>", kSvg, "text is not a shape");
    rejects("<svg viewBox=\"0 0 24 24\"><use href=\"#missing\" /></svg>", kSvg,
            "use names a missing definition");
    rejects("<svg viewBox=\"0 0 24 24\"><pattern id=\"p\" /></svg>", kSvg,
            "an unsupported element is not a shape");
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
    rejects("<svg viewBox=\"0 0 24 24\" width={8} height={8} style={{ ...base }}>"
            "<path d=\"M0 0h1\" fill=\"red\" /><path d=\"M2 2h1\" /></svg>",
            kSvg, "a multi-paint style spread is rejected");
}

// The lowering half of `<picture>` (html-aliases.md section 5.1): today the rewrite keeps the
// `<img>`, so a picture with sources lowers to the same single-source `Image` as the bare `<img>`.
// This pins that contract while #1299's `<picture>`/`<source>` lowering (priority groups) is under
// way; when it lands, this test flips to expecting a grouped `sources` payload.
std::string ir_text_no_source(const tessera::compiler::ir::Node& node);

// Lowers a module through the whole front end (parse, shim pass -- where the picture rewrite runs,
// analysis, lowering) and returns the root node's IR text with the `source` span removed, so two
// forms that produce the same tree compare equal regardless of where they were written.
std::string lower_root_text(const std::string& source) {
    auto parsed = parse_module(source);
    if (!parsed.ok()) {
        return "<parse-error>";
    }
    const SourceMap map(source);
    DiagnosticSink sink(map, Limits{});
    expand_shims(*parsed.root, sink);
    const tessera::compiler::rules::AnalyzedModule analyzed =
        tessera::compiler::rules::analyze_module(*parsed.root, map);
    if (analyzed.has_errors()) {
        return "<analysis-error>";
    }
    const tessera::compiler::lowering::ModuleSource module_source{"ui/Pic.tsx", parsed.root.get(),
                                                                  &analyzed, &map};
    const auto lowered = tessera::compiler::lowering::lower_module(module_source, "demo");
    if (!lowered) {
        return "<lower-error:" + std::string(lowered.error().front().code) + ">";
    }
    std::string text;
    for (const tessera::compiler::ir::Component& component : lowered->components) {
        text += "comp " + component.name + "\n" + ir_text_no_source(component.root);
    }
    return text;
}

// One node's IR text (children and props) without any `source` span, recursively.
std::string ir_text_no_source(const tessera::compiler::ir::Node& node) {
    std::string out = "kind=" + std::string(tessera::compiler::ir::node_kind_name(node.kind));
    for (const tessera::compiler::ir::ImageSourceGroup& group : node.image_sources) {
        out += " sources{media=" + group.media + " sizes=" + group.sizes + " candidates=[";
        for (const tessera::compiler::ir::ImageSourceFile& file : group.candidates) {
            out += file.src + ";";
        }
        out += "]}";
    }
    for (const auto& [name, expr] : node.props) {
        // A literal prop's value is the assertion's subject (`src`, `alt`); a dynamic one only
        // needs to differ, so its reference id or a marker is enough.
        std::string value = "null";
        if (expr) {
            if (expr->kind == tessera::compiler::ir::ExprKind::Literal) {
                if (const auto* text = std::get_if<std::string>(&expr->literal)) {
                    value = "\"" + *text + "\"";
                } else if (const auto* number = std::get_if<std::int64_t>(&expr->literal)) {
                    value = std::to_string(*number);
                } else if (const auto* real = std::get_if<double>(&expr->literal)) {
                    value = std::to_string(*real);
                } else if (const auto* flag = std::get_if<bool>(&expr->literal)) {
                    value = *flag ? "true" : "false";
                }
            } else {
                value = "expr:" + expr->id;
            }
        }
        out += " " + name + "=" + value;
    }
    for (const auto& child : node.children) {
        out += "\n  " + ir_text_no_source(child);
    }
    if (node.fallback) {
        out += "\n fallback " + ir_text_no_source(*node.fallback);
    }
    return out;
}

void test_picture_lowers_to_its_img() {
    const std::string imports = "import { View, Image } from \"tessera\";\n";
    const std::string picture =
        imports + "export function Pic() {\n"
                  "  return <View><picture>"
                  "<source media=\"(min-width: 800px)\" srcSet=\"wide.png 1x, wide@2x.png 2x\" />"
                  "<img src=\"narrow.png\" alt=\"x\" /></picture></View>;\n"
                  "}\n";
    const std::string bare = imports +
                             "export function Pic() {\n"
                             "  return <View><img src=\"narrow.png\" alt=\"x\" /></View>;\n"
                             "}\n";
    const std::string pictured = lower_root_text(picture);
    const std::string plain = lower_root_text(bare);
    check(pictured != plain,
          "a <picture> with a `media` source lowers to a structured list, not the bare <img>");
    check(pictured.find("media=(min-width 800px)") != std::string::npos ||
              pictured.find("media=(min-width: 800px)") != std::string::npos,
          "the media source reaches the IR as a source group");
    // The `<img>` fallback must be the last group, or a window matching no source paints nothing.
    check(pictured.find("sources{media= sizes= candidates=[narrow.png;]}") != std::string::npos,
          "the <img> fallback is the trailing source group");
}

// The one `<picture>` form the flat `Image` encoding can carry: a single media-less `<source>` with
// a `srcSet` and a `sizes`, over an `<img src>` fallback, lowers to that `<img>` plus the source's
// `srcSet`/`sizes` -- i.e. exactly what the author would have written on the `<img>` directly.
void test_picture_folds_a_plain_srcset_source() {
    const std::string imports = "import { View, Image } from \"tessera\";\n";
    const std::string picture = imports +
                                "export function Pic() {\n"
                                "  return <View><picture>"
                                "<source srcSet=\"a.png 1x, a@2x.png 2x\" sizes=\"100vw\" />"
                                "<img src=\"a.png\" alt=\"x\" /></picture></View>;\n"
                                "}\n";
    const std::string folded = imports +
                               "export function Pic() {\n"
                               "  return <View><img src=\"a.png\" alt=\"x\" "
                               "srcSet=\"a.png 1x, a@2x.png 2x\" sizes=\"100vw\" /></View>;\n"
                               "}\n";
    check(lower_root_text(picture) == lower_root_text(folded),
          "a single media-less <source srcSet> folds onto the <img>'s srcSet");

    // Two sources are two priority groups: they become a structured list, not the bare <img>.
    const std::string two_sources = imports +
                                    "export function Pic() {\n"
                                    "  return <View><picture>"
                                    "<source srcSet=\"a.png 1x\" /><source srcSet=\"b.png 2x\" />"
                                    "<img src=\"c.png\" alt=\"x\" /></picture></View>;\n"
                                    "}\n";
    const std::string bare = imports + "export function Pic() {\n"
                                       "  return <View><img src=\"c.png\" alt=\"x\" /></View>;\n"
                                       "}\n";
    check(lower_root_text(two_sources) != lower_root_text(bare),
          "two <source>s lower to a structured source list, not the bare <img>");
    check(lower_root_text(two_sources).find("sources{media= sizes= candidates=[c.png;]}") !=
              std::string::npos,
          "two <source>s still keep the <img> as the trailing group");
}

void test_picture() {
    // A source with a `type` (and no media) still needs the structured list: the flat `srcSet` form
    // cannot carry the format, so it becomes an `img` with a `sources` group.
    const Rewritten out = rewrite("<picture><source srcSet=\"a.webp\" type=\"image/webp\" /><img "
                                  "src=\"a.png\" alt=\"x\" /></picture>");
    check_eq(out.dumped,
             dump_module(wrap("<img src=\"a.png\" alt=\"x\" sources={[{ type: \"image/webp\", "
                              "candidates: [{ src: \"a.webp\" }] }, { candidates: [{ src: "
                              "\"a.png\" }] }]} />")),
             "a typed source becomes a structured sources group, with the img as the last group");
    // Issue #1212: every picture that lowers warns once that the tag is approximated.
    check_eq(out.codes, "TESSERA_JSX_HTML_APPROX;", "a typed source drops nothing");
    check(!out.error && out.message.find("`<picture>` is approximated: ") == 0 &&
              out.message.find(tessera::compiler::kPictureDeviation) != std::string::npos,
          "the warning names the deviation");
    check_eq(rewrite("<picture><img src=\"a.png\" alt=\"x\" /></picture>").codes,
             "TESSERA_JSX_HTML_APPROX;", "a picture with no source drops nothing");
    // A single media-less `<source srcSet>` folds onto the `<img>`.
    const Rewritten folded =
        rewrite("<picture><source srcSet=\"a.png 1x, a@2x.png 2x\" sizes=\"100vw\" />"
                "<img src=\"a.png\" alt=\"x\" /></picture>");
    check_eq(folded.dumped,
             dump_module(wrap("<img src=\"a.png\" alt=\"x\" srcSet=\"a.png 1x, a@2x.png 2x\" "
                              "sizes=\"100vw\" />")),
             "a plain srcset source folds onto the img");
    check_eq(folded.codes, "TESSERA_JSX_HTML_APPROX;", "folding a plain source drops nothing");
    rejects("<picture><source srcSet=\"a.webp\" /></picture>", kSvg, "a picture needs an img");
    rejects("<picture><div /><img src=\"a\" alt=\"\" /></picture>", kSvg,
            "a picture holds only source and img");

    // Decision 2 of #1299: a source whose `type` this build cannot decode is dropped with a
    // warning, not shipped as a candidate the runtime would only fail to decode.
    const Rewritten dropped = rewrite("<picture><source srcSet=\"a.avif\" type=\"image/avif\" />"
                                      "<img src=\"a.png\" alt=\"x\" /></picture>");
    check_eq(dropped.dumped, dump_module(wrap("<img src=\"a.png\" alt=\"x\" />")),
             "an undecodable source is dropped and the img remains");
    check_eq(dropped.codes, "TESSERA_JSX_HTML_APPROX;TESSERA_JSX_PICTURE_SOURCE;",
             "dropping an undecodable source warns");
    // A source `type` may carry parameters; the media type before `;` is what is checked, and a
    // decodable type (here WebP) is kept.
    const Rewritten parameterized =
        rewrite("<picture><source srcSet=\"a.webp\" type=\"IMAGE/WEBP; codecs=vp8\" />"
                "<img src=\"a.png\" alt=\"x\" /></picture>");
    check(parameterized.codes == "TESSERA_JSX_HTML_APPROX;",
          "a decodable type with parameters is kept");
    check(parameterized.dumped.find("image/webp\"") != std::string::npos ||
              parameterized.dumped.find("IMAGE/WEBP") != std::string::npos,
          "the kept source carries its type");
    // A picture whose every source is dropped still keeps its img and lowers to the bare fallback.
    const Rewritten all_dropped =
        rewrite("<picture><source srcSet=\"a.avif\" type=\"image/avif\" />"
                "<img src=\"a.png\" alt=\"x\" /></picture>");
    check_eq(all_dropped.codes, "TESSERA_JSX_HTML_APPROX;TESSERA_JSX_PICTURE_SOURCE;",
             "the only remaining case is the img fallback");
    // An `https://` candidate is a network source (#1300) and is kept.
    const Rewritten https =
        rewrite("<picture><source media=\"(min-width: 800px)\" "
                "srcSet=\"https://example.com/a.png\" /><img src=\"a.png\" alt=\"x\" /></picture>");
    check(https.codes == "TESSERA_JSX_HTML_APPROX;", "an https source is not dropped");
    check(https.dumped.find("https://example.com/a.png") != std::string::npos,
          "the https candidate reaches the sources");
    // #1359: the `<picture>` type filter is per target, and the warning names the source and the
    // target. A format the target decodes is kept; when every `<source>` is dropped and the `<img>`
    // names no fallback, "no source left" is an error (decision 2 of #1299).
    const Rewritten linux_drop = rewrite("<picture><source srcSet=\"a.avif\" type=\"image/avif\" />"
                                         "<img src=\"a.png\" alt=\"x\" /></picture>",
                                         "linux");
    check_eq(linux_drop.dumped, dump_module(wrap("<img src=\"a.png\" alt=\"x\" />")),
             "a target without AVIF drops the AVIF source");
    check_eq(linux_drop.codes, "TESSERA_JSX_HTML_APPROX;TESSERA_JSX_PICTURE_SOURCE;",
             "dropping an AVIF source for the target warns");
    check(!linux_drop.error, "a dropped source with a fallback is a warning, not an error");
    check(linux_drop.message.find("a.avif") != std::string::npos &&
              linux_drop.message.find("linux") != std::string::npos,
          "the warning names the source and the target: " + linux_drop.message);
    const Rewritten linux_kept = rewrite("<picture><source srcSet=\"a.webp\" type=\"image/webp\" />"
                                         "<img src=\"a.png\" alt=\"x\" /></picture>",
                                         "linux");
    check(linux_kept.codes == "TESSERA_JSX_HTML_APPROX;",
          "a target that decodes WebP keeps the WebP source");
    const Rewritten no_source_left =
        rewrite("<picture><source srcSet=\"a.avif\" type=\"image/avif\" />"
                "<img alt=\"x\" /></picture>",
                "linux");
    check(no_source_left.error, "no source left for the target is an error");
    check_eq(no_source_left.codes, "TESSERA_JSX_PICTURE_SOURCE;",
             "the no-source-left error keeps the picture code");
    check(no_source_left.message.find("no source left") != std::string::npos &&
              no_source_left.message.find("linux") != std::string::npos,
          "the error names the target and the empty chain: " + no_source_left.message);
    // A malformed srcSet keeps the `<img>` and warns TESSERA_JSX_PICTURE_SOURCE.
    const Rewritten malformed =
        rewrite("<picture><source srcSet=\"a.png 3q\" /><img src=\"a.png\" alt=\"x\" /></picture>");
    check_eq(malformed.dumped, dump_module(wrap("<img src=\"a.png\" alt=\"x\" />")),
             "a malformed source srcSet keeps the img");
    check_eq(malformed.codes, "TESSERA_JSX_HTML_APPROX;TESSERA_JSX_PICTURE_SOURCE;",
             "a malformed srcSet warns");

    // A `<source>` outside a `<picture>` is not an HTML tag this subset maps: lowering refuses it.
    const std::string imports = "import { View } from \"tessera\";\n";
    const std::string outside = imports + "export function Pic() {\n"
                                          "  return <View><source srcSet=\"a.png 1x\" /></View>;\n"
                                          "}\n";
    check_eq(lower_root_text(outside), "<lower-error:TESSERA_JSX_SUBSET_HTML_TAG>",
             "a source outside a picture is refused");

    // Any other scheme is not a source V1 loads: dropped like the others, and the warning names the
    // real reason.
    const Rewritten url =
        rewrite("<picture><source media=\"(min-width: 800px)\" "
                "srcSet=\"http://example.com/a.png\" /><img src=\"a.png\" alt=\"x\" /></picture>");
    check_eq(url.dumped, dump_module(wrap("<img src=\"a.png\" alt=\"x\" />")),
             "a URL source is dropped and the img remains");
    check_eq(url.codes, "TESSERA_JSX_HTML_APPROX;TESSERA_JSX_PICTURE_SOURCE;",
             "a URL source warns");
    check(url.message.find("#1300") != std::string::npos,
          "a URL source's warning points at #1300, not 'malformed'");
}

} // namespace

int main() {
    test_shapes();
    test_groups();
    test_opacity_and_transform();
    test_multi_paint();
    test_rejections();
    test_picture_lowers_to_its_img();
    test_picture_folds_a_plain_srcset_source();
    test_picture();
    return finish("jsx svg tests");
}
