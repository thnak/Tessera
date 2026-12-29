// SPDX-License-Identifier: MIT

#include "icon_animate_parse.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <utility>

namespace tessera::icons::detail {
namespace {

[[nodiscard]] bool is_space(char c) {
    return c == ' ' || c == '\n' || c == '\t' || c == '\r';
}

[[nodiscard]] std::optional<double> number_of(std::string_view text) {
    while (!text.empty() && is_space(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && is_space(text.back())) {
        text.remove_suffix(1);
    }
    double value = 0.0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || result.ec != std::errc() || result.ptr != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] std::string number_text(double value) {
    char buffer[32];
    const double rounded = std::round(value * 10000.0) / 10000.0;
    const auto result =
        std::to_chars(buffer, buffer + sizeof buffer, rounded == 0.0 ? 0.0 : rounded);
    return std::string(buffer, result.ptr);
}

[[nodiscard]] std::vector<std::string> split(std::string_view text, char separator) {
    std::vector<std::string> parts;
    std::size_t at = 0;
    while (at <= text.size()) {
        const std::size_t end = std::min(text.find(separator, at), text.size());
        std::string_view part = text.substr(at, end - at);
        while (!part.empty() && is_space(part.front())) {
            part.remove_prefix(1);
        }
        while (!part.empty() && is_space(part.back())) {
            part.remove_suffix(1);
        }
        if (!part.empty()) {
            parts.emplace_back(part);
        }
        at = end + 1;
    }
    return parts;
}

[[nodiscard]] std::vector<double> numbers(std::string_view text) {
    std::vector<double> out;
    std::string spaced(text);
    std::ranges::replace(spaced, ',', ' ');
    for (const std::string& part : split(spaced, ' ')) {
        if (const auto value = number_of(part)) {
            out.push_back(*value);
        } else {
            return {};
        }
    }
    return out;
}

// A SMIL clock value: "1.5s", "200ms" or bare seconds.
[[nodiscard]] std::optional<double> clock(std::string_view text) {
    if (text.ends_with("ms")) {
        const auto value = number_of(text.substr(0, text.size() - 2));
        return value ? std::optional<double>(*value / 1000.0) : std::nullopt;
    }
    if (text.ends_with('s')) {
        text.remove_suffix(1);
    }
    return number_of(text);
}

// The letters of path data: two shapes interpolate only when these match.
[[nodiscard]] std::string commands(std::string_view d) {
    std::string out;
    for (const char c : d) {
        if ((c >= 'a' && c <= 'z' && c != 'e') || (c >= 'A' && c <= 'Z' && c != 'E')) {
            out.push_back(c);
        }
    }
    return out;
}

// One animation element resolved to seconds and CSS values.
struct Track {
    std::string property; // CSS property name
    double begin = 0.0;
    double duration = 0.0;
    double repeat = 1.0; // 0 = indefinite
    bool freeze = false;
    bool discrete = false;
    std::vector<std::string> values; // CSS values
    std::vector<double> times;       // 0..1, one per value
    std::vector<std::string> easing; // one per interval, empty for linear
    std::string origin;              // transform-origin, transforms only
};

[[nodiscard]] std::expected<std::string, std::string>
css_value(const std::string& property, const std::string& transform, const std::string& raw,
          std::uint32_t width, std::uint32_t height, std::string& origin) {
    if (property != "transform") {
        if (property == "stroke-dashoffset" || property == "opacity") {
            const auto value = number_of(raw);
            if (!value) {
                return std::unexpected("value `" + raw + "` is not a number");
            }
            return number_text(*value);
        }
        return raw;
    }
    const std::vector<double> v = numbers(raw);
    const double x_scale = 100.0 / width;
    const double y_scale = 100.0 / height;
    if (transform == "rotate" && (v.size() == 1 || v.size() == 3)) {
        const double cx = v.size() == 3 ? v[1] : 0.0;
        const double cy = v.size() == 3 ? v[2] : 0.0;
        const std::string at = number_text(cx * x_scale) + "% " + number_text(cy * y_scale) + "%";
        if (!origin.empty() && origin != at) {
            return std::unexpected("the rotation centre moves");
        }
        origin = at;
        return "rotate(" + number_text(v[0]) + "deg)";
    }
    if (transform == "translate" && (v.size() == 1 || v.size() == 2)) {
        return "translate(" + number_text(v[0] * x_scale) + "%, " +
               number_text((v.size() == 2 ? v[1] : 0.0) * y_scale) + "%)";
    }
    if (transform == "scale" && (v.size() == 1 || v.size() == 2)) {
        origin = "0% 0%";
        return "scale(" + number_text(v[0]) + ", " + number_text(v.size() == 2 ? v[1] : v[0]) + ")";
    }
    return std::unexpected("animateTransform type `" + transform + "`");
}

[[nodiscard]] std::expected<double, std::string>
begin_of(const Element& animation, const std::map<std::string, double>& ends) {
    const std::string begin = animation.attribute("begin");
    if (begin.empty()) {
        return 0.0;
    }
    if (const std::size_t dot = begin.find(".end"); dot != std::string::npos) {
        const auto found = ends.find(begin.substr(0, dot));
        std::string_view rest = std::string_view(begin).substr(dot + 4);
        double offset = 0.0;
        if (!rest.empty()) {
            const bool minus = rest.front() == '-';
            const auto value = clock(rest.substr(1));
            if ((rest.front() != '+' && !minus) || !value) {
                return std::unexpected("begin `" + begin + "`");
            }
            offset = minus ? -*value : *value;
        }
        if (found == ends.end()) {
            return std::unexpected("begin `" + begin + "` names no earlier animation");
        }
        return found->second + offset;
    }
    if (const auto value = clock(begin)) {
        return *value;
    }
    return std::unexpected("begin `" + begin + "`");
}

[[nodiscard]] std::expected<Track, std::string>
read_track(const Element& animation, const std::map<std::string, std::string>& base,
           std::string_view d, std::uint32_t width, std::uint32_t height,
           std::map<std::string, double>& ends) {
    Track track;
    if (animation.name == "animateMotion") {
        return std::unexpected("animateMotion");
    }
    if (animation.has("additive") || animation.has("accumulate") || animation.has("end") ||
        animation.has("by")) {
        return std::unexpected("`additive`, `accumulate`, `end` or `by`");
    }
    const bool transform = animation.name == "animateTransform";
    track.property = transform ? "transform" : animation.attribute("attributeName");
    static constexpr std::string_view kProperties[] = {
        "stroke-dashoffset", "stroke-dasharray", "opacity", "fill", "stroke", "d", "transform"};
    if (std::ranges::find(kProperties, track.property) == std::end(kProperties)) {
        return std::unexpected("attribute `" + track.property + "`");
    }
    const auto begin = begin_of(animation, ends);
    if (!begin) {
        return std::unexpected(begin.error());
    }
    track.begin = *begin;
    const bool is_set = animation.name == "set";
    const auto duration = clock(animation.attribute("dur"));
    if (!is_set && (!duration || *duration <= 0.0)) {
        return std::unexpected("`dur` is missing");
    }
    track.duration = is_set ? 0.001 : *duration;
    if (const std::string repeat = animation.attribute("repeatCount"); !repeat.empty()) {
        const auto count = number_of(repeat);
        if (repeat != "indefinite" && (!count || *count <= 0.0)) {
            return std::unexpected("repeatCount `" + repeat + "`");
        }
        track.repeat = repeat == "indefinite" ? 0.0 : *count;
    }
    track.freeze = is_set || animation.attribute("fill") == "freeze";

    std::vector<std::string> raw = split(animation.attribute("values"), ';');
    if (raw.empty() && animation.has("to")) {
        std::string from = animation.attribute("from");
        if (from.empty()) {
            const auto found = base.find(track.property);
            if (track.property == "d") {
                from = std::string(d);
            } else if (found != base.end()) {
                from = found->second;
            } else if (track.property == "stroke-dashoffset") {
                from = "0";
            } else if (track.property == "opacity") {
                from = "1";
            } else if (!is_set) {
                return std::unexpected("`to` without a starting value");
            }
        }
        raw = is_set ? std::vector<std::string>{animation.attribute("to")}
                     : std::vector<std::string>{from, animation.attribute("to")};
    }
    if (is_set && raw.size() == 1) {
        raw.push_back(raw.front());
    }
    if (raw.size() < 2) {
        return std::unexpected("no values to animate between");
    }
    for (const std::string& value : raw) {
        auto css = css_value(track.property, animation.attribute("type"), value, width, height,
                             track.origin);
        if (!css) {
            return std::unexpected(css.error());
        }
        track.values.push_back(std::move(*css));
    }
    if (track.property == "d") {
        for (const std::string& value : track.values) {
            if (commands(value) != commands(d)) {
                return std::unexpected("`d` shapes with different commands");
            }
        }
    }
    const std::string mode = animation.attribute("calcMode");
    track.discrete = mode == "discrete" || is_set;
    if (!mode.empty() && mode != "linear" && mode != "discrete" && mode != "spline") {
        return std::unexpected("calcMode `" + mode + "`");
    }
    const std::size_t count = track.values.size();
    if (const std::string times = animation.attribute("keyTimes"); !times.empty()) {
        for (const std::string& part : split(times, ';')) {
            const auto value = number_of(part);
            if (!value) {
                return std::unexpected("keyTimes `" + times + "`");
            }
            track.times.push_back(*value);
        }
        if (track.times.size() != count || track.times.front() != 0.0 ||
            !std::ranges::is_sorted(track.times)) {
            return std::unexpected("keyTimes `" + times + "`");
        }
    } else {
        const std::size_t intervals = track.discrete ? count : count - 1;
        for (std::size_t i = 0; i < count; ++i) {
            track.times.push_back(static_cast<double>(i) / static_cast<double>(intervals));
        }
    }
    if (mode == "spline") {
        for (const std::string& part : split(animation.attribute("keySplines"), ';')) {
            const std::vector<double> p = numbers(part);
            if (p.size() != 4) {
                return std::unexpected("keySplines");
            }
            track.easing.push_back("cubic-bezier(" + number_text(p[0]) + ", " + number_text(p[1]) +
                                   ", " + number_text(p[2]) + ", " + number_text(p[3]) + ")");
        }
        if (track.easing.size() != count - 1) {
            return std::unexpected("keySplines does not match the values");
        }
    }
    if (const std::string id = animation.attribute("id"); !id.empty() && track.repeat > 0.0) {
        ends[id] = track.begin + track.duration * track.repeat;
    }
    return track;
}

struct Frame {
    double at = 0.0; // seconds from the merged animation's start
    std::string value;
    std::string easing; // of the interval that starts here
};

// Consecutive, finite animations of one property become one timeline that holds between them.
[[nodiscard]] std::expected<Track, std::string> merge(std::vector<Track> tracks,
                                                      const std::string& base) {
    if (tracks.size() == 1) {
        return std::move(tracks.front());
    }
    std::ranges::stable_sort(tracks, {}, &Track::begin);
    const double start = tracks.front().begin;
    std::vector<Frame> frames;
    double end = start;
    std::string held = base;
    for (const Track& track : tracks) {
        if (track.repeat != 1.0 || track.discrete || track.begin < end - 1e-9) {
            return std::unexpected("overlapping or repeating animations of `" + track.property +
                                   "`");
        }
        if (track.begin > end + 1e-9) {
            frames.push_back({end - start, held, "step-end"});
        }
        for (std::size_t i = 0; i < track.values.size(); ++i) {
            frames.push_back({track.begin - start + track.times[i] * track.duration,
                              track.values[i], i < track.easing.size() ? track.easing[i] : ""});
        }
        end = track.begin + track.duration;
        held = track.freeze ? track.values.back() : base;
    }
    Track merged = tracks.back();
    merged.begin = start;
    merged.duration = end - start;
    merged.values.clear();
    merged.times.clear();
    merged.easing.clear();
    for (const Frame& frame : frames) {
        merged.values.push_back(frame.value);
        merged.times.push_back(frame.at / merged.duration);
        merged.easing.push_back(frame.easing);
    }
    return merged;
}

[[nodiscard]] std::string keyframes(const std::string& name, const Track& track) {
    std::string out = "@keyframes " + name + " {\n";
    for (std::size_t i = 0; i < track.values.size(); ++i) {
        out += "  " + number_text(track.times[i] * 100.0) + "% {\n    " + track.property + ": " +
               track.values[i] + ";\n";
        if (i < track.easing.size() && !track.easing[i].empty()) {
            out += "    animation-timing-function: " + track.easing[i] + ";\n";
        }
        out += "  }\n";
    }
    // Discrete values hold until the end.
    if (track.times.back() < 1.0) {
        out += "  100% {\n    " + track.property + ": " + track.values.back() + ";\n  }\n";
    }
    return out + "}\n\n";
}

} // namespace

std::expected<ShapeCss, std::string>
shape_css(const std::string& class_name, const std::vector<const Element*>& animations,
          const std::map<std::string, std::string>& base, std::string_view d, std::uint32_t width,
          std::uint32_t height, std::map<std::string, double>& ends) {
    // Declaration order of the first animation of each property, so the output is deterministic.
    std::vector<std::pair<std::string, std::vector<Track>>> properties;
    for (const Element* animation : animations) {
        auto track = read_track(*animation, base, d, width, height, ends);
        if (!track) {
            return std::unexpected(track.error());
        }
        auto found = std::ranges::find(properties, track->property,
                                       &std::pair<std::string, std::vector<Track>>::first);
        if (found == properties.end()) {
            properties.push_back({track->property, {}});
            found = properties.end() - 1;
        }
        found->second.push_back(std::move(*track));
    }
    ShapeCss css;
    std::string declarations;
    for (const auto& [name, value] : base) {
        declarations += "  " + name + ": " + value + ";\n";
    }
    if (declarations.empty() && properties.empty()) {
        return css;
    }
    std::string frames;
    std::string list;
    std::string end_state;
    for (auto& [property, tracks] : properties) {
        const auto found = base.find(property);
        const std::string rest = found != base.end()               ? found->second
                                 : property == "opacity"           ? "1"
                                 : property == "stroke-dashoffset" ? "0"
                                                                   : tracks.front().values.front();
        auto track = merge(std::move(tracks), rest);
        if (!track) {
            return std::unexpected(track.error());
        }
        if (!track->origin.empty()) {
            declarations += "  transform-origin: " + track->origin + ";\n";
        }
        const std::string name = class_name + "-" + property;
        frames += keyframes(name, *track);
        list += (list.empty() ? "" : ", ") + name + " " + number_text(track->duration) + "s " +
                (track->discrete ? "step-end" : "linear") + " " + number_text(track->begin) + "s " +
                (track->repeat == 0.0 ? "infinite" : number_text(track->repeat)) + " " +
                (track->freeze ? "forwards" : "none");
        // The end state under reduced motion: a frozen value; a loop or a removed fill keeps the
        // base value.
        if (track->freeze && track->repeat != 0.0) {
            end_state += "    " + property + ": " + track->values.back() + ";\n";
        }
    }
    css.rule = "." + class_name + " {\n" + declarations +
               (list.empty() ? "" : "  animation: " + list + ";\n") + "}\n\n" + frames;
    if (!list.empty()) {
        css.still = "  ." + class_name + " {\n    animation: none;\n" + end_state + "  }\n";
    }
    return css;
}

} // namespace tessera::icons::detail
