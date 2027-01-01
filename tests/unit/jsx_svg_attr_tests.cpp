// SPDX-License-Identifier: MIT

// The dash attributes, `pathLength` and shape `className` of the `<svg>` rewrite.

#include "jsx_svg_rewrite_util.hpp"

#include <string>
#include <string_view>

namespace {

using namespace jsx_test;
using jsx_svg_rewrite::rewrite;
using jsx_svg_rewrite::wrap;

constexpr std::string_view kSvg = "TESSERA_JSX_SUBSET_SVG";
constexpr std::string_view kFillBox =
    "style={{ position: \"absolute\", left: 0, top: 0, width: \"100%\", height: \"100%\" }}";

void same(std::string_view written, std::string_view stands_for, std::string_view message) {
    check_eq(rewrite(written).dumped, dump_module(wrap(stands_for)), message);
    check_eq(rewrite(written).codes, "", std::string(message) + ": no diagnostic");
}

void rejects(std::string_view written, std::string_view message) {
    check_eq(rewrite(written).codes, std::string(kSvg) + ";", message);
}

void test_dash_and_shape_classes() {
    same("<svg viewBox=\"0 0 24 24\" stroke=\"red\" strokeDasharray=\"4 2\"><path d=\"M0 0h1\" "
         "fill=\"none\" /></svg>",
         "<Path d=\"M0 0h1\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"red\" "
         "strokeDasharray=\"4 2\" />",
         "a dash array is carried to the Path");
    same("<svg viewBox=\"0 0 24 24\" className=\"icon\"><path d=\"M0 0h1\" className=\"land\" "
         "/></svg>",
         "<Path d=\"M0 0h1\" viewBox=\"0 0 24 24\" fill=\"#000000\" className=\"icon land\" />",
         "one shape's class joins the svg's");
    same("<svg viewBox=\"0 0 24 24\" width={8} height={8}><path d=\"M0 0h1\" className=\"a\" />"
         "<path d=\"M2 2h1\" /></svg>",
         "<View style={{ position: \"relative\", width: 8, height: 8 }}><Path d=\"M0 0h1\" "
         "viewBox=\"0 0 24 24\" fill=\"#000000\" className=\"a\" " +
             std::string(kFillBox) +
             " /><Path d=\"M2 2h1\" viewBox=\"0 0 24 24\" fill=\"#000000\" " +
             std::string(kFillBox) + " /></View>",
         "a shape's class starts its own run");
    rejects("<svg viewBox=\"0 0 24 24\"><path d=\"M0 0\" className={name} /></svg>",
            "a dynamic shape class is rejected");
    rejects("<svg viewBox=\"0 0 24 24\" className={name}><path d=\"M0 0\" className=\"a\" /></svg>",
            "a dynamic svg class cannot join a shape's");
    rejects("<svg viewBox=\"0 0 24 24\"><g className=\"a\"><path d=\"M0 0\" /></g></svg>",
            "a group has no class");
}

void test_dynamic_dash_and_path_length() {
    same("<svg viewBox=\"0 0 24 24\" strokeDashoffset={offset}><path d=\"M0 0h1\" pathLength={1} "
         "/></svg>",
         "<Path d=\"M0 0h1\" viewBox=\"0 0 24 24\" fill=\"#000000\" pathLength={1} "
         "strokeDashoffset={offset} />",
         "the svg's expression and the shape's pathLength land on the Path");
    same("<svg viewBox=\"0 0 24 24\" width={8} height={8}><path d=\"M0 0h1\" /><path d=\"M2 2h1\" "
         "strokeDashoffset={offset} /><path d=\"M3 3h1\" /></svg>",
         "<View style={{ position: \"relative\", width: 8, height: 8 }}><Path d=\"M0 0h1\" "
         "viewBox=\"0 0 24 24\" fill=\"#000000\" " +
             std::string(kFillBox) +
             " /><Path d=\"M2 2h1\" viewBox=\"0 0 24 24\" fill=\"#000000\" "
             "strokeDashoffset={offset} " +
             std::string(kFillBox) +
             " /><Path d=\"M3 3h1\" viewBox=\"0 0 24 24\" fill=\"#000000\" " +
             std::string(kFillBox) + " /></View>",
         "a shape with an expression is a run of its own");
    same("<svg viewBox=\"0 0 24 24\" strokeDashoffset={root}><path d=\"M0 0h1\" "
         "strokeDashoffset={2} /></svg>",
         "<Path d=\"M0 0h1\" viewBox=\"0 0 24 24\" fill=\"#000000\" strokeDashoffset=\"2\" />",
         "the shape's own value is the nearer one");
    rejects("<svg viewBox=\"0 0 24 24\"><g strokeDashoffset={o}><path d=\"M0 0\" /></g></svg>",
            "a group has no Path for an expression");
    rejects("<svg viewBox=\"0 0 24 24\" pathLength={1}><path d=\"M0 0\" /></svg>",
            "pathLength belongs to a shape");
    rejects("<svg viewBox=\"0 0 24 24\"><path d=\"M0 0\" pathLength={n} /></svg>",
            "pathLength is a literal");
    rejects(
        "<svg viewBox=\"0 0 24 24\" width={8} height={8} strokeDashoffset={o}><path d=\"M0 0h1\" "
        "/><path d=\"M1 1h1\" stroke=\"red\" /></svg>",
        "several paints have no one Path for the root's expression");
}

} // namespace

int main() {
    test_dash_and_shape_classes();
    test_dynamic_dash_and_path_length();
    return finish("jsx_svg_attr");
}
