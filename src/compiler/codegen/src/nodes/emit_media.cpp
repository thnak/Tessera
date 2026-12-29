// SPDX-License-Identifier: MIT

#include "emit_media.hpp"
#include "expr/emit_expr.hpp"
#include "expr/value_ops.hpp"
#include "plan/emit_dynamic_collect.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

enum class PropType : std::uint8_t { Boolean, Number, Text };

struct MediaProp {
    std::string_view name;
    std::string_view setter;
    PropType type;
};

constexpr MediaProp kProps[] = {
    {"src", "set_src", PropType::Text},
    {"defaultPlaying", "set_default_playing", PropType::Boolean},
    {"playing", "set_playing", PropType::Boolean},
    {"defaultPosition", "set_default_position", PropType::Number},
    {"position", "set_position", PropType::Number},
    {"volume", "set_volume", PropType::Number},
    {"muted", "set_muted", PropType::Boolean},
    {"loop", "set_loop", PropType::Boolean},
    {"rate", "set_rate", PropType::Number},
    {"preload", "set_preload", PropType::Text},
    {"quality", "set_quality", PropType::Text},
    {"audioTrack", "set_audio_track", PropType::Text},
    {"fit", "set_fit", PropType::Text},
    {"poster", "set_poster", PropType::Text},
    {"controls", "set_controls", PropType::Boolean},
};

constexpr MediaProp kLottieProps[] = {
    {"src", "set_src", PropType::Text},
    {"defaultPlaying", "set_default_playing", PropType::Boolean},
    {"playing", "set_playing", PropType::Boolean},
    {"loop", "set_loop", PropType::Boolean},
    {"speed", "set_speed", PropType::Number},
    {"segmentStart", "set_segment_start", PropType::Number},
    {"segmentEnd", "set_segment_end", PropType::Number},
    {"marker", "set_marker", PropType::Text},
    {"fit", "set_fit", PropType::Text},
};

std::string update_method(const MediaSite& site) {
    return "update_media_" + std::to_string(site.ordinal);
}

const ir::Expr* prop_value(const ir::Node& node, std::string_view name) {
    const auto at = node.props.find(std::string(name));
    return at == node.props.end() ? nullptr : at->second.get();
}

// A constant `playing` or `position` can never follow the element, so it is where playback starts,
// not a control: `<video autoplay muted>` can still be paused, and `currentTime={12}` seeks once.
std::string_view setter_of(const MediaProp& prop, const ir::Expr& value) {
    if (value.kind == ir::ExprKind::Literal) {
        if (prop.name == "playing") {
            return "set_default_playing";
        }
        if (prop.name == "position") {
            return "set_default_position";
        }
    }
    return prop.setter;
}

bool emit_text_prop(CppWriter& writer, const ir::Component& component,
                    std::span<const ir::RecordType> records, const ir::Expr& value,
                    const std::string& call, std::string& error) {
    if (const std::optional<std::string> text = static_text_value(&value)) {
        writer.line(call + escape_string(*text) + ");");
        return true;
    }
    if (const ExprEmission emission = emit_expr(value, component); emission.error.empty()) {
        writer.line(call + emission.text + ");");
        return true;
    }
    // An interpolated template or a concatenation is formatted into a string first.
    writer.line("{");
    ++writer.indent;
    writer.line("std::string value;");
    if (!emit_value_ops(writer, value, component, records, {}, "", "value", error)) {
        return false;
    }
    writer.line(call + "value);");
    --writer.indent;
    writer.line("}");
    return true;
}

std::string_view event_kind(std::string_view jsx_name) {
    return jsx_name.substr(2); // `onSeeked` is MediaEventKind::Seeked
}

} // namespace

void emit_media_header_include(CppWriter& writer, const std::vector<MediaSite>& sites) {
    if (sites.empty()) {
        return;
    }
    writer.line("#include \"tessera/ui/behavior/host_services.hpp\"");
    const auto lottie = [](const MediaSite& site) { return is_lottie_node(*site.node); };
    if (std::any_of(sites.begin(), sites.end(), lottie)) {
        writer.line("#include \"tessera/ui/lottie/lottie_binding.hpp\"");
    }
    if (!std::all_of(sites.begin(), sites.end(), lottie)) {
        writer.line("#include \"tessera/ui/media/media_binding.hpp\"");
    }
}

void emit_media_declarations(CppWriter& writer, const std::vector<MediaSite>& sites) {
    for (const MediaSite& site : sites) {
        const std::string kind(ir::node_kind_name(site.node->kind));
        if (is_lottie_node(*site.node)) {
            writer.line("// The decoder and playback of the `Lottie` with pre-order index " +
                        std::to_string(site.ordinal) + ".");
            writer.line("tessera::ui::lottie::LottieBinding " + media_member(site.ordinal) + ";");
            writer.line("void " + update_method(site) + "();");
            continue;
        }
        writer.line("// The player, surface and chrome of the `" + kind +
                    "` with pre-order index " + std::to_string(site.ordinal) + ".");
        writer.line("tessera::ui::media::MediaBinding " + media_member(site.ordinal) +
                    "{tessera::ui::media::MediaElementKind::" + kind + "};");
        writer.line("void " + update_method(site) + "();");
    }
}

bool emit_media_sources(CppWriter& writer, const ir::Component& component,
                        std::span<const ir::RecordType> records,
                        const std::vector<MediaSite>& sites, std::string& error) {
    for (const MediaSite& site : sites) {
        writer.open("void " + component.name + "::" + update_method(site) + "()");
        const std::span<const MediaProp> props = is_lottie_node(*site.node)
                                                     ? std::span<const MediaProp>(kLottieProps)
                                                     : std::span<const MediaProp>(kProps);
        for (const MediaProp& prop : props) {
            const ir::Expr* value = prop_value(*site.node, prop.name);
            if (value == nullptr) {
                continue;
            }
            const std::string call = "this->" + media_member(site.ordinal) + "." +
                                     std::string(setter_of(prop, *value)) + "(";
            if (prop.type == PropType::Text) {
                if (!emit_text_prop(writer, component, records, *value, call, error)) {
                    return false;
                }
                continue;
            }
            const ExprEmission emission = emit_expr(*value, component);
            if (!emission.error.empty()) {
                error = "TESSERA_CODEGEN_UNSUPPORTED: `" + std::string(prop.name) + "` of `" +
                        site.node->id + "`: " + emission.error;
                return false;
            }
            writer.line(call +
                        (prop.type == PropType::Number
                             ? "static_cast<double>(" + emission.text + ")"
                             : emission.text) +
                        ");");
        }
        writer.close("");
        writer.line("");
    }
    return true;
}

void emit_media_update(CppWriter& writer, const std::vector<MediaSite>& sites) {
    for (const MediaSite& site : sites) {
        writer.line("this->" + update_method(site) + "();");
    }
}

void emit_media_node(NodeEmitContext& context) {
    const bool lottie = is_lottie_node(context.node);
    if (!lottie && !is_media_node(context.node)) {
        return;
    }
    const std::string member = "this->" + media_member(context.ordinal);
    for (const EventAdapter& adapter : context.state.adapters) {
        if (adapter.ordinal == context.ordinal && adapter.lottie) {
            context.writer.line(member + ".on(tessera::ui::lottie::LottieEventKind::" +
                                std::string(event_kind(adapter.jsx_name)) + ", &" +
                                adapter.function + ", this);");
        }
    }
    for (const EventAdapter& adapter : context.state.adapters) {
        if (adapter.ordinal == context.ordinal && adapter.media) {
            context.writer.line(member + ".on(tessera::ui::media::MediaEventKind::" +
                                std::string(event_kind(adapter.jsx_name)) + ", &" +
                                adapter.function + ", this);");
        }
    }
    if (!context.node.media_sources.empty()) {
        context.writer.line(member + ".set_sources({");
        for (const ir::MediaSourceDecl& source : context.node.media_sources) {
            context.writer.line("    tessera::ui::media::MediaSource{" + escape_string(source.src) +
                                ", " + escape_string(source.type) + "},");
        }
        context.writer.line("});");
    }
    context.writer.line("this->" + update_method(MediaSite{context.ordinal, &context.node}) +
                        "();");
    context.writer.line(member + ".build(*" + context.variable + ");");
}

} // namespace tessera::compiler::codegen::internal
