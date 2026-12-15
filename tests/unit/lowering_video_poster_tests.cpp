// SPDX-License-Identifier: MIT

// `<video>` poster-only (html-aliases.md section 3.9, #1158): the poster becomes the `Image src`,
// playback attributes warn once per element and drop, and children are rejected with the
// poster-only code (the future SourceSelectionPolicy phase owns multi-source selection).
// Split from lowering_nodes_tests.cpp at the 500-line gate; shares its test util.

#include "lowering_nodes_test_util.hpp"

namespace {

using namespace lowering_nodes_test;

void test_video_poster_becomes_image_src() {
    const auto fixture = parse(component("", "<video poster=\"thumbnails/hero.png\" width={320} "
                                             "controls autoplay />"));
    const auto result = lower(*fixture);
    check(result.has_value(), "video poster lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    check_eq(std::string(node_kind(result->component.root)), "Image", "video lowers onto Image");
    check_eq(expr_text(result->component.root.props.at("src").get()),
             "{\"kind\":\"literal\",\"value\":\"thumbnails/hero.png\"}",
             "the poster becomes the Image src");
    check_eq(expr_text(result->component.root.style.at("width").get()),
             "{\"kind\":\"literal\",\"value\":\"320px\"}", "a numeric width becomes style dp");
    std::size_t poster_warnings = 0;
    for (const jsx::Diagnostic& warning : result->warnings) {
        if (warning.code == "TESSERA_JSX_VIDEO_POSTER_ONLY") {
            ++poster_warnings;
        }
    }
    check_eq(std::to_string(poster_warnings), "1", "two playback attributes warn once per element");
}

void test_video_without_poster_is_an_empty_box() {
    const auto bare = parse(component("", "<video width=\"640\" height=\"360\" />"));
    const auto bare_result = lower(*bare);
    check(bare_result.has_value(), "a poster-less video lowers to an empty box");
    if (bare_result) {
        check(bare_result->component.root.props.find("src") ==
                  bare_result->component.root.props.end(),
              "no poster means no src");
    }
}

void test_video_children_rejected_poster_only() {
    const auto child = parse_raw(component("", "<video><source src=\"a.mp4\" /></video>"));
    const auto child_result = lower(*child);
    check_eq(first_code(child_result), "TESSERA_JSX_VIDEO_POSTER_ONLY",
             "a <source> child is rejected with the poster-only code");
}

// The poster paints as the same node an equivalent `<img>` lowers to: same kind, same `src`,
// so the raster path (and any golden) is the Image one, not a parallel video path.
void test_video_poster_matches_equivalent_img() {
    const auto video = parse(component("", "<video poster=\"thumbnails/hero.png\" />"));
    const auto img = parse(component("", "<img src=\"thumbnails/hero.png\" alt=\"\" />"));
    const auto video_result = lower(*video);
    const auto img_result = lower(*img);
    check(video_result.has_value() && img_result.has_value(),
          "video poster and equivalent img both lower: " + describe_errors(*video, video_result) +
              " / " + describe_errors(*img, img_result));
    if (!video_result || !img_result) {
        return;
    }
    check_eq(std::string(node_kind(video_result->component.root)),
             std::string(node_kind(img_result->component.root)),
             "video and img lower to the same node kind");
    check_eq(expr_text(video_result->component.root.props.at("src").get()),
             expr_text(img_result->component.root.props.at("src").get()),
             "video src equals the equivalent img src");
}

} // namespace

int main() {
    test_video_poster_becomes_image_src();
    test_video_without_poster_is_an_empty_box();
    test_video_children_rejected_poster_only();
    test_video_poster_matches_equivalent_img();
    return finish("lowering video poster tests");
}
