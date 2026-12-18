// SPDX-License-Identifier: MIT
//
// `<text>` inside an `<svg>` (issue #1159): the conservative host-`Text` subset. Supported text
// becomes a positioned, absolutely laid-out `Text` child with the SVG baseline mapped through
// `baselineOffset`; unsupported attributes, children and features are named
// TESSERA_JSX_SUBSET_SVG errors rather than silently approximated.

#include "jsx_svg_rewrite_util.hpp"

#include <string>
#include <string_view>

namespace {

using jsx_svg_rewrite::rewrite;
using jsx_test::check;
using jsx_test::check_eq;
using namespace jsx_test;

constexpr std::string_view kSvg = "TESSERA_JSX_SUBSET_SVG";

void same(std::string_view written, std::string_view stands_for, std::string_view message) {
    const auto out = rewrite(written);
    check_eq(out.codes, "", std::string(message) + ": no diagnostic");
    check_eq(out.dumped, dump_module(jsx_svg_rewrite::wrap(stands_for)), message);
}

void test_position_style() {
    same("<svg viewBox=\"0 0 24 24\" width={24} height={24}><text x=\"4\" y=\"18\" "
         "fontSize=\"8\">hi</text></svg>",
         "<View style={{ position: \"relative\", width: 24, height: 24 }}>"
         "<Text style={{ position: \"absolute\", left: 4, top: 18, color: \"#000000\", "
         "fontSize: 8, whiteSpace: \"nowrap\" }} baselineOffset={0}>hi</Text></View>",
         "a text element becomes an absolute host Text with x/y and a baseline offset");
    same("<svg viewBox=\"0 0 10 10\" width={40} height={20} fill=\"#ff0000\" "
         "fillOpacity=\"0.5\" opacity={0.8}><text x=\"1\" y=\"2\" fontFamily=\"monospace\" "
         "fontWeight=\"bold\" fontSize=\"3\">Hi</text></svg>",
         "<View style={{ position: \"relative\", width: 40, height: 20 }}>"
         "<Text style={{ position: \"absolute\", left: 12, top: 4, color: \"#ff0000\", "
         "fontSize: 6, whiteSpace: \"nowrap\", fontFamily: \"monospace\", fontWeight: 700, "
         "opacity: 0.4 }} baselineOffset={0}>Hi</Text></View>",
         "meet scaling, letterboxing, inherited fill/opacity and font attributes map to style");
    same("<svg viewBox=\"2 4 12 12\" width={24} height={24}><text x=\"4\" y=\"7\" "
         "fontWeight={700} fill=\"currentColor\">A</text></svg>",
         "<View style={{ position: \"relative\", width: 24, height: 24 }}>"
         "<Text style={{ position: \"absolute\", left: 4, top: 6, "
         "fontSize: 32, whiteSpace: \"nowrap\", fontWeight: 700 }} baselineOffset={0}>A</Text>"
         "</View>",
         "a non-zero viewBox origin subtracts, a numeric weight stays numeric and currentColor "
         "keeps the inherited host colour");
    same("<svg viewBox=\"0 0 10 10\" width={10} height={10}><text y=\"7\" fontWeight=\"normal\">"
         "N</text></svg>",
         "<View style={{ position: \"relative\", width: 10, height: 10 }}>"
         "<Text style={{ position: \"absolute\", left: 0, top: 7, color: \"#000000\", "
         "fontSize: 16, whiteSpace: \"nowrap\", fontWeight: 400 }} baselineOffset={0}>N</Text>"
         "</View>",
         "the normal keyword maps to 400");
}

void test_layers() {
    const auto out = rewrite("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
                             "<rect x=\"0\" y=\"0\" width=\"24\" height=\"24\" fill=\"#e04040\" />"
                             "<text x=\"4\" y=\"18\" fontSize=\"8\">hi</text>"
                             "<rect x=\"0\" y=\"0\" width=\"24\" height=\"24\" fill=\"#4070e0\" />"
                             "</svg>");
    check_eq(out.codes, "", "mixed shapes and text need no diagnostic");
    const auto text_pos = out.dumped.find("(element Text");
    const auto first_pos = out.dumped.find("(element Path");
    check(text_pos != std::string::npos && first_pos != std::string::npos && first_pos < text_pos,
          "the View layers keep source order (Path, Text)");
    const auto second_pos = out.dumped.rfind("(element Path");
    check(second_pos != std::string::npos && text_pos < second_pos,
          "the second Path follows the text");
    check(out.dumped.find("(element View") != std::string::npos, "mixed layers become a View");
    const auto only = rewrite("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
                              "<text x=\"2\" y=\"20\">solo</text></svg>");
    check_eq(only.codes, "", "a text-only svg is accepted");
    check(only.dumped.find("(element View") != std::string::npos &&
              only.dumped.find("(element Text") != std::string::npos,
          "a text-only svg becomes a View holding the Text");
    const auto cleared = rewrite("<svg viewBox=\"0 0 24 24\" width={24} height={24} "
                                 "stroke=\"red\"><text stroke=\"none\">x</text></svg>");
    check_eq(cleared.codes, "", "a text stroke can explicitly clear an inherited stroke");
}

void test_rejections() {
    const auto rejects = [](std::string_view written, std::string_view message) {
        const auto out = rewrite(written);
        check_eq(out.codes, std::string(kSvg) + ";", message);
        check(out.error, std::string(message) + ": is an error");
        check(!out.suggestion.empty(), std::string(message) + ": carries the fix");
    };
    rejects("<svg viewBox=\"0 0 24 24\"><text>hi</text></svg>",
            "text needs literal width/height to scale its coordinates");
    rejects("<svg viewBox=\"0 0 24 24\" width={24}><text>hi</text></svg>",
            "text needs both width and height");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text x=\"10%\" y=\"4\">hi</text></svg>",
            "a percentage x is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text transform=\"translate(2 3)\">hi</text></svg>",
            "a transform on text is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<g transform=\"scale(2)\"><text>hi</text></g></svg>",
            "an ancestor transform on text is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text>hi<tspan>there</tspan></text></svg>",
            "a tspan child is rejected by name");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text>hi {name}</text></svg>",
            "a dynamic text child is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text></text></svg>",
            "an empty text element is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text textAnchor=\"middle\">hi</text></svg>",
            "text-anchor middle is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text textAnchor=\"end\">hi</text></svg>",
            "text-anchor end is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text dominantBaseline=\"middle\">hi</text></svg>",
            "dominant-baseline middle is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<defs><linearGradient id=\"g\"><stop offset=\"0\" stopColor=\"#000\" />"
            "</linearGradient></defs><text fill=\"url(#g)\">hi</text></svg>",
            "a gradient text fill is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text fill=\"none\">hi</text></svg>",
            "fill none on text is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text stroke=\"red\">hi</text></svg>",
            "a text stroke is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24} stroke=\"red\">"
            "<text>hi</text></svg>",
            "an inherited stroke on text is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text letterSpacing=\"1\">hi</text></svg>",
            "an unsupported text attribute is rejected by name");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text fontSize=\"150%\">hi</text></svg>",
            "a percentage font size is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text fontWeight=\"heavy\">hi</text></svg>",
            "an unknown font weight is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text fontWeight=\"bolder\">hi</text></svg>",
            "a relative bolder weight is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text fontWeight=\"lighter\">hi</text></svg>",
            "a relative lighter weight is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" width={24} height={24}>"
            "<text {...rest}>hi</text></svg>",
            "an attribute spread on text is rejected");
}

} // namespace

int main() {
    test_position_style();
    test_layers();
    test_rejections();
    return finish("jsx svg text tests");
}
