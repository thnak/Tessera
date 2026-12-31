// SPDX-License-Identifier: MIT

// The `strokeDasharray` and shape `className` of the `<svg>` rewrite.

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

} // namespace

int main() {
    test_dash_and_shape_classes();
    return finish("jsx_svg_attr");
}
