// SPDX-License-Identifier: MIT
//
// The animated icon converter (docs/specs/components/AnimatedIcon.md): SMIL becomes `Path` nodes
// and CSS keyframes, and what a `Path` cannot animate is refused with a reason.

#include "icon_animate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace tessera::icons;

int failures = 0;

void check(bool condition, std::string_view what) {
    if (!condition) {
        tessera::testing::err() << "icons_animate: " << what << "\n";
        ++failures;
    }
}

bool contains(std::string_view haystack, std::string_view needle) {
    return haystack.find(needle) != std::string_view::npos;
}

AnimatedOutput convert(std::string body) {
    const auto built = build_animated_icons({AnimatedSource{"set:icon", std::move(body), 24, 24}});
    check(built.has_value(), "a well formed body converts");
    return built ? *built : AnimatedOutput{};
}

constexpr std::string_view kDraw =
    R"(<path fill="none" stroke="currentColor" stroke-width="2" stroke-dasharray="20" )"
    R"(stroke-dashoffset="20" d="M5 12h14"><animate id="a" fill="freeze" )"
    R"(attributeName="stroke-dashoffset" dur="0.4s" values="20;0"/></path>)"
    R"(<path fill="none" stroke="currentColor" d="M12 5v14"><animate fill="freeze" )"
    R"(attributeName="opacity" begin="a.end+0.1s" dur="0.2s" values="0;1"/></path>)";

void test_draw_and_sequence() {
    const AnimatedOutput out = convert(std::string(kDraw));
    check(out.diagnostics.empty(), "a stroke drawing has no diagnostic");
    check(contains(out.tsx, "name === \"set:icon\""), "the glyph selects by name");
    check(contains(out.tsx, "className=\"ticon-path tai-set-icon-0\""), "an animated path class");
    check(contains(out.tsx, "d=\"M5 12h14\""), "the path data is kept");
    check(contains(out.css, "@keyframes tai-set-icon-0-stroke-dashoffset"), "keyframes");
    check(contains(out.css, "0.4s linear 0s 1 forwards"), "duration and freeze");
    check(contains(out.css, "0.2s linear 0.5s 1 forwards"), "`id.end+offset` is resolved");
    check(contains(out.css, "@media (prefers-reduced-motion: reduce)"), "a reduced motion rule");
    check(contains(out.css, "animation: none;"), "reduced motion stops the animation");
    check(convert(std::string(kDraw)).css == out.css, "the output is deterministic");
}

void test_rotation() {
    const AnimatedOutput out =
        convert(R"(<path fill="none" stroke="currentColor" d="M12 3a9 9 0 0 1 9 9">)"
                R"(<animateTransform attributeName="transform" type="rotate" dur="1s" )"
                R"(repeatCount="indefinite" values="0 12 12;360 12 12"/></path>)");
    check(out.diagnostics.empty(), "a rotation converts");
    check(contains(out.css, "transform-origin: 50% 50%;"), "the centre becomes the origin");
    check(contains(out.css, "rotate(360deg)"), "the angle");
    check(contains(out.css, "infinite"), "a loop repeats");
}

void test_refusals() {
    const AnimatedOutput masked = convert(R"(<mask id="m"><path d="M0 0h1"/></mask>)");
    check(
        masked.diagnostics.size() == 1 &&
            contains(masked.diagnostics.front(), "TESSERA_ICON_ANIMATION_UNSUPPORTED: set:icon") &&
            contains(masked.diagnostics.front(), "<mask> element"),
        "a mask is refused by name");
    check(!contains(masked.tsx, "set:icon"), "a refused icon is left out");

    const AnimatedOutput width =
        convert(R"(<path stroke="currentColor" d="M5 12h14"><animate attributeName="stroke-width" )"
                R"(dur="1s" values="1;2"/></path>)");
    check(width.diagnostics.size() == 1 &&
              contains(width.diagnostics.front(), "attribute `stroke-width`"),
          "an unsupported animated attribute is named");
    check(contains(width.tsx, "name === \"set:icon\"") && !contains(width.css, "@keyframes"),
          "its static first frame is drawn");

    const AnimatedOutput morph = convert(
        R"(<path d="M0 0h1"><animate attributeName="d" dur="1s" values="M0 0h1;M0 0L1 1"/></path>)");
    check(morph.diagnostics.size() == 1, "path shapes with other commands are refused");

    check(!build_animated_icons({AnimatedSource{"set:bad", "<g><path d=\"M0\"/>", 24, 24}}),
          "an unclosed element fails the import");
}

void test_static_first_frame() {
    check(has_animation(kDraw), "SMIL is detected");
    check(!has_animation(R"(<path d="M0 0h1"/>)"), "a static body");
    const std::string stripped = strip_animation(kDraw);
    check(!has_animation(stripped) && contains(stripped, "M5 12h14") &&
              contains(stripped, "M12 5v14"),
          "stripping keeps the shapes");
}

} // namespace

int main() {
    test_draw_and_sequence();
    test_rotation();
    test_refusals();
    test_static_first_frame();
    return failures == 0 ? 0 : 1;
}
