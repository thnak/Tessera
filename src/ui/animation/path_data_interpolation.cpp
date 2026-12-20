// SPDX-License-Identifier: MIT
//
// Typed `d` interpolation (issue #1322). The grammar is parsed at prepare; this file only blends
// the absolute command points and formats the result, with the same `%.4f` precision contract the
// other typed interpolators use.

#include "tessera/ui/animation/path_data_interpolation.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace tessera::ui::animation {
namespace {

// Monotonic process-wide counter; the animation sampler is UI-thread only, like the rest of the
// runtime, so a plain integer is enough.
std::uint64_t g_morph_rejections = 0;

float round_argument(double value) {
    if (std::abs(value) < 0.00005) {
        return 0.0f;
    }
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", value);
    return std::strtof(buffer, nullptr);
}

style::PathDataPoint blend_point(const style::PathDataPoint& from, const style::PathDataPoint& to,
                                 double t) {
    return {round_argument(from.x + (static_cast<double>(to.x) - from.x) * t),
            round_argument(from.y + (static_cast<double>(to.y) - from.y) * t)};
}

void append_number(std::string& out, float value) {
    if (std::abs(value) < 0.00005f) {
        value = 0.0f;
    }
    char buffer[48] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", static_cast<double>(value));
    std::string text(buffer);
    while (!text.empty() && text.back() == '0') {
        text.pop_back();
    }
    if (!text.empty() && text.back() == '.') {
        text.pop_back();
    }
    if (text.empty() || text == "-0") {
        text = "0";
    }
    out += text;
}

void append_point(std::string& out, const style::PathDataPoint& point) {
    out += ' ';
    append_number(out, point.x);
    out += ' ';
    append_number(out, point.y);
}

char command_letter(style::PathDataCommandKind kind) noexcept {
    switch (kind) {
    case style::PathDataCommandKind::move_to:
        return 'M';
    case style::PathDataCommandKind::line_to:
        return 'L';
    case style::PathDataCommandKind::quad_to:
        return 'Q';
    case style::PathDataCommandKind::cubic_to:
        return 'C';
    case style::PathDataCommandKind::close:
        return 'Z';
    }
    return 'Z';
}

} // namespace

std::uint64_t path_data_morph_rejections() noexcept {
    return g_morph_rejections;
}

bool path_data_morph_compatible(const style::PathDataValue& from,
                                const style::PathDataValue& to) noexcept {
    if (from.commands.size() != to.commands.size()) {
        return false;
    }
    for (std::size_t i = 0; i < from.commands.size(); ++i) {
        if (from.commands[i].kind != to.commands[i].kind) {
            return false;
        }
    }
    return true;
}

std::optional<style::PathDataValue> interpolate_path_data_typed(const style::PathDataValue& from,
                                                                const style::PathDataValue& to,
                                                                double t) {
    if (!std::isfinite(t)) {
        return std::nullopt;
    }
    if (!path_data_morph_compatible(from, to)) {
        ++g_morph_rejections;
        return std::nullopt;
    }
    style::PathDataValue result;
    result.commands.reserve(from.commands.size());
    for (std::size_t i = 0; i < from.commands.size(); ++i) {
        const style::PathDataCommand& a = from.commands[i];
        const style::PathDataCommand& b = to.commands[i];
        style::PathDataCommand command;
        command.kind = a.kind;
        if (a.kind != style::PathDataCommandKind::close) {
            command.p0 = blend_point(a.p0, b.p0, t);
            if (a.kind == style::PathDataCommandKind::cubic_to) {
                command.p1 = blend_point(a.p1, b.p1, t);
                command.p2 = blend_point(a.p2, b.p2, t);
            } else if (a.kind == style::PathDataCommandKind::quad_to) {
                command.p1 = blend_point(a.p1, b.p1, t);
            }
        }
        result.commands.push_back(command);
    }
    return result;
}

void format_path_data_typed_into(std::string& out, const style::PathDataValue& value) {
    out.clear();
    for (const style::PathDataCommand& command : value.commands) {
        out += command_letter(command.kind);
        switch (command.kind) {
        case style::PathDataCommandKind::move_to:
        case style::PathDataCommandKind::line_to:
            append_point(out, command.p0);
            break;
        case style::PathDataCommandKind::quad_to:
            append_point(out, command.p0);
            append_point(out, command.p1);
            break;
        case style::PathDataCommandKind::cubic_to:
            append_point(out, command.p0);
            append_point(out, command.p1);
            append_point(out, command.p2);
            break;
        case style::PathDataCommandKind::close:
            break;
        }
    }
}

} // namespace tessera::ui::animation
