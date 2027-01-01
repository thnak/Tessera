// SPDX-License-Identifier: MIT

// `<video>` / `<audio>` HTML lowering (docs/specs/media-components-v1.md section 3.2; #1301,
// #1793): src/source to the media source list, attribute mapping (width/height layout size,
// currentTime -> position, defaultMuted -> uncontrolled muted, preload, autoplay with muted),
// one diagnostic per ignored attribute, and deferred `<track>`.

#include "lowering_nodes_test_util.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace {

using namespace lowering_nodes_test;

std::string literal_string(std::string_view value) {
    return "{\"kind\":\"literal\",\"value\":\"" + std::string(value) + "\"}";
}

std::string literal_number(std::string_view value) {
    return "{\"kind\":\"literal\",\"value\":" + std::string(value) + "}";
}

std::string literal_text(std::string_view value) {
    return "{\"kind\":\"literal\",\"value\":" + std::string(value) + "}";
}

std::size_t count_warnings(const lowering::LoweredComponent& result, std::string_view code) {
    std::size_t count = 0;
    for (const jsx::Diagnostic& warning : result.warnings) {
        if (warning.code == code) {
            ++count;
        }
    }
    return count;
}

std::string first_warning_message(const lowering::LoweredComponent& result, std::string_view code) {
    for (const jsx::Diagnostic& warning : result.warnings) {
        if (warning.code == code) {
            return warning.message;
        }
    }
    return {};
}

void test_video_src_shorthand_and_attribute_mapping() {
    const auto fixture = parse(component(
        "", "<video src=\"clips/hero.mp4\" controls loop muted preload=\"none\" poster=\"p.png\" "
            "currentTime={12.5} width={640} height=\"360\" />"));
    const auto result = lower(*fixture);
    check(result.has_value(), "video lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& node = result->component.root;
    check_eq(std::string(node_kind(node)), "Video", "video lowers onto the Video component");
    check(node.media_sources.size() == 1 && node.media_sources[0].src == "clips/hero.mp4" &&
              node.media_sources[0].type.empty(),
          "src lowers to one media source (the shorthand)");
    check_eq(expr_text(node.props.at("controls").get()), literal_text("true"),
             "controls becomes the bool prop");
    check_eq(expr_text(node.props.at("loop").get()), literal_text("true"),
             "loop becomes the bool prop");
    check_eq(expr_text(node.props.at("muted").get()), literal_text("true"),
             "muted becomes the bool prop");
    check_eq(expr_text(node.props.at("preload").get()), literal_string("none"),
             "preload is the prop value");
    check_eq(expr_text(node.props.at("poster").get()), literal_string("p.png"),
             "poster becomes the prop");
    check_eq(expr_text(node.props.at("position").get()), literal_number("12.5"),
             "currentTime maps to position");
    check_eq(expr_text(node.style.at("width").get()), literal_string("640px"),
             "width becomes layout size");
    check_eq(expr_text(node.style.at("height").get()), literal_string("360px"),
             "height becomes layout size");
}

void test_audio_and_source_children() {
    const auto fixture =
        parse(component("", "<audio controls><source src=\"a.mp3\" type=\"audio/mpeg\" />"
                            "<source src=\"b.ogg\" type=\"audio/ogg; codecs=opus\" /></audio>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "audio lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& node = result->component.root;
    check_eq(std::string(node_kind(node)), "AudioPlayer", "audio lowers onto AudioPlayer");
    check(node.media_sources.size() == 2 && node.media_sources[0].src == "a.mp3" &&
              node.media_sources[0].type == "audio/mpeg" && node.media_sources[1].src == "b.ogg" &&
              node.media_sources[1].type == "audio/ogg; codecs=opus",
          "source children fill the ordered media source list with their types");
    check_eq(expr_text(node.props.at("controls").get()), literal_text("true"),
             "audio controls maps");
}

void test_default_muted_and_autoplay() {
    {
        const auto fixture = parse(component("", "<video src=\"a.mp4\" defaultMuted autoplay />"));
        const auto result = lower(*fixture);
        check(result.has_value(),
              "defaultMuted autoplay lowers: " + describe_errors(*fixture, result));
        if (result) {
            const ir::Node& node = result->component.root;
            check_eq(expr_text(node.props.at("muted").get()), literal_text("true"),
                     "defaultMuted becomes uncontrolled muted");
            check_eq(expr_text(node.props.at("playing").get()), literal_text("true"),
                     "autoplay maps to playing when muted");
        }
    }
    {
        const auto fixture =
            parse(component("", "<video src=\"a.mp4\" autoPlay muted loop playsInline />"));
        const auto result = lower(*fixture);
        check(result.has_value(),
              "React autoPlay muted loop lowers: " + describe_errors(*fixture, result));
        if (result) {
            check_eq(expr_text(result->component.root.props.at("playing").get()),
                     literal_text("true"), "autoPlay maps to playing when muted");
        }
    }
    {
        const auto fixture = parse(component("", "<video src=\"a.mp4\" autoPlay />"));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == "TESSERA_JSX_MEDIA_AUTOPLAY_UNMUTED",
              "autoPlay without muted is a diagnostic");
    }
    {
        const auto fixture = parse(component("", "<video src=\"a.mp4\" autoplay />"));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == "TESSERA_JSX_MEDIA_AUTOPLAY_UNMUTED",
              "autoplay without muted/defaultMuted is a diagnostic");
    }
    {
        const auto fixture = parse(component("", "<video src=\"a.mp4\" muted defaultMuted />"));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == "TESSERA_JSX_PROP_CONFLICT",
              "muted and defaultMuted conflict");
    }
}

void test_ignored_attributes_are_diagnosed_once_each() {
    const auto fixture =
        parse(component("", "<video src=\"a.mp4\" playsInline crossorigin controlslist "
                            "disablePictureInPicture disableRemotePlayback />"));
    const auto result = lower(*fixture);
    check(result.has_value(),
          "ignored attributes still lower: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    check_eq(std::to_string(count_warnings(*result, "TESSERA_JSX_MEDIA_ATTR_IGNORED")), "5",
             "one diagnostic per ignored attribute");
    const std::string message = first_warning_message(*result, "TESSERA_JSX_MEDIA_ATTR_IGNORED");
    check(message.find("playsInline") != std::string::npos,
          "the diagnostic names the ignored attribute");
    for (const char* ignored : {"playsInline", "crossorigin", "controlslist",
                                "disablePictureInPicture", "disableRemotePlayback"}) {
        bool named = false;
        for (const jsx::Diagnostic& warning : result->warnings) {
            if (warning.code == "TESSERA_JSX_MEDIA_ATTR_IGNORED" &&
                warning.message.find(ignored) != std::string::npos) {
                named = true;
            }
        }
        check(named, std::string("the ignored attribute ") + ignored + " is named");
    }
}

void test_track_deferred_and_source_errors() {
    {
        const auto fixture = parse(component(
            "", "<video src=\"a.mp4\"><track kind=\"captions\" src=\"c.vtt\" /></video>"));
        const auto result = lower(*fixture);
        check(result.has_value(),
              "track child keeps lowering: " + describe_errors(*fixture, result));
        if (result) {
            check_eq(std::to_string(count_warnings(*result, "TESSERA_JSX_MEDIA_TRACK_DEFERRED")),
                     "1", "<track> is deferred with one warning");
            check_eq(std::to_string(result->component.root.media_sources.size()), "1",
                     "the src shorthand is kept alongside the deferred track");
        }
    }
    {
        const auto fixture = parse(component("", "<video src=\"a.mp4\"><track /></video>"));
        const auto result = lower(*fixture);
        std::size_t tracks = 0;
        if (result) {
            tracks = count_warnings(*result, "TESSERA_JSX_MEDIA_TRACK_DEFERRED");
        }
        check(result.has_value() && tracks == 1, "an attribute-less track is still deferred once");
    }
    {
        const auto fixture = parse(component("", "<video src=\"a.mp4\"><View /></video>"));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == "TESSERA_IR_UNSUPPORTED",
              "a non-source child is rejected");
    }
    {
        const auto fixture =
            parse(component("", "<video src=\"a.mp4\"><source src=\"a.mp4\" /></video>"));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == "TESSERA_JSX_PROP_CONFLICT",
              "src and a source child conflict");
    }
    {
        const auto fixture = parse(component("", "<video><source /></video>"));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == "TESSERA_IR_MALFORMED",
              "a source child needs src");
    }
    {
        const auto fixture = parse(component("", "<video src=\"a.mp4\" preload=\"sometimes\" />"));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == "TESSERA_JSX_SUBSET_HTML_ATTR",
              "an unknown preload value is rejected");
    }
}

void test_dynamic_current_time_and_width_expression() {
    const auto fixture =
        parse(component("", "<audio src=\"a.mp3\" currentTime={1 + 2} width=\"320\" />"));
    const auto result = lower(*fixture);
    check(result.has_value(),
          "audio dynamic position lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& node = result->component.root;
    check_eq(std::string(node_kind(node)), "AudioPlayer", "audio kind");
    check_eq(expr_text(node.props.at("position").get()),
             "{\"kind\":\"binary\",\"op\":\"+\",\"left\":{\"kind\":\"literal\","
             "\"value\":1},\"right\":{\"kind\":\"literal\",\"value\":2}}",
             "a currentTime expression lowers to the position prop");
    check_eq(expr_text(node.style.at("width").get()), literal_string("320px"), "width layout size");
}

} // namespace

int main() {
    test_video_src_shorthand_and_attribute_mapping();
    test_audio_and_source_children();
    test_default_muted_and_autoplay();
    test_ignored_attributes_are_diagnosed_once_each();
    test_track_deferred_and_source_errors();
    test_dynamic_current_time_and_width_expression();
    return finish("lowering media html tests");
}
