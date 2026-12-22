// SPDX-License-Identifier: MIT

// `<Video>` / `<AudioPlayer>` lowering (docs/specs/media-components-v1.md section 3; #1301): the
// literal `sources` list, the required source and label, the controlled/uncontrolled pairs, the
// chrome class and the typed event payload.

#include "lowering_nodes_test_util.hpp"

#include <string>
#include <string_view>

namespace {

using namespace lowering_nodes_test;

void rejects(std::string_view element, std::string_view code, const std::string& message) {
    const auto fixture = parse(component("", element));
    const auto result = lower(*fixture);
    check(!result.has_value() && first_code(result) == code, message);
}

void test_sources_label_and_class() {
    const auto fixture = parse(component(
        "", "<Video sources={[{ src: \"a.webm\", type: \"video/webm\" }, { src: \"a.mp4\" }]} "
            "label=\"Tour\" className=\"hero\" defaultPlaying />"));
    const auto result = lower(*fixture);
    check(result.has_value(), "Video lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& node = result->component.root;
    check(node.media_sources.size() == 2 && node.media_sources[0].src == "a.webm" &&
              node.media_sources[0].type == "video/webm" && node.media_sources[1].src == "a.mp4" &&
              node.media_sources[1].type.empty(),
          "the literal list keeps its order and types");
    check(node.props.find("sources") == node.props.end() &&
              node.props.find("label") == node.props.end(),
          "neither stays a plain prop");
    check_eq(expr_text(node.props.at("aria-label").get()),
             "{\"kind\":\"literal\",\"value\":\"Tour\"}", "label is the accessible name");
    check_eq(expr_text(node.props.at("className").get()),
             "{\"kind\":\"literal\",\"value\":\"tmed tmed-video hero\"}", "the chrome class");
    check(node.props.find("controls") == node.props.end(), "the component keeps its controls");
}

void test_html_draws_no_controls_unless_asked() {
    const auto fixture = parse(component("", "<audio src=\"a.mp3\" />"));
    const auto result = lower(*fixture);
    check(result.has_value(), "audio lowers: " + describe_errors(*fixture, result));
    if (result) {
        check_eq(expr_text(result->component.root.props.at("controls").get()),
                 "{\"kind\":\"literal\",\"value\":false}", "no controls attribute, no chrome");
    }
}

void test_rejections() {
    rejects("<Video label=\"Tour\" />", "TESSERA_JSX_PROP_REQUIRED", "a source is required");
    rejects("<AudioPlayer src=\"a.mp3\" />", "TESSERA_JSX_PROP_REQUIRED", "a label is required");
    rejects("<Video label=\"T\" src=\"a.mp4\" sources={[{ src: \"b.mp4\" }]} />",
            "TESSERA_JSX_PROP_CONFLICT", "src and sources conflict");
    rejects("<Video label=\"T\" src=\"a.mp4\" playing={true} defaultPlaying />",
            "TESSERA_JSX_PROP_CONFLICT", "playing and defaultPlaying conflict");
    rejects("<Video label=\"T\" src=\"a.mp4\" position={1} defaultPosition={2} />",
            "TESSERA_JSX_PROP_CONFLICT", "position and defaultPosition conflict");
    rejects("<Video label=\"T\" sources={[]} />", "TESSERA_IR_UNSUPPORTED", "an empty list");
    rejects("<Video label=\"T\" sources={[\"a.mp4\"]} />", "TESSERA_IR_UNSUPPORTED",
            "an entry is an object");
    rejects("<Video label=\"T\" sources={[{ src: \"a.mp4\", media: \"x\" }]} />",
            "TESSERA_IR_UNSUPPORTED", "an unknown key");
    rejects("<Video label=\"T\" sources={[{ type: \"video/mp4\" }]} />", "TESSERA_IR_UNSUPPORTED",
            "an entry needs src");
}

} // namespace

int main() {
    test_sources_label_and_class();
    test_html_draws_no_controls_unless_asked();
    test_rejections();
    return finish("lowering media props tests");
}
