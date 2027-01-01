// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/path_data_parse.hpp"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <string_view>
#include <system_error>

namespace tessera::ui::style {
namespace {

bool is_separator(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == ',';
}

constexpr std::string_view kCommands = "MmLlHhVvCcSsQqTtAaZz";

bool is_command(char c) noexcept {
    return kCommands.find(c) != std::string_view::npos;
}

// Parses absolute SVG path data (SVG 1.1 section 8.3) into the commands the vector path model
// carries. Every implicit repeat after a command is handled in a loop: `M 0 0 10 0` is a moveto
// then a lineto, and `L 1 1 2 2` two linetos.
class Parser {
public:
    explicit Parser(std::string_view text)
        : text_(text) {}

    PathDataParseResult run() {
        PathDataParseResult result;
        skip();
        if (at_end()) {
            result.invalid = true;
            return result;
        }
        if (!is_command(text_[at_])) {
            result.invalid = true;
            return result;
        }
        while (true) {
            skip();
            if (at_end()) {
                break;
            }
            const char command = text_[at_];
            if (!is_command(command)) {
                result.invalid = true;
                return result;
            }
            ++at_;
            if (command == 'A' || command == 'a') {
                result.unsupported = true;
                return result;
            }
            if (!emit(command, result)) {
                return result;
            }
        }
        result.value.commands = std::move(commands_);
        return result;
    }

private:
    bool at_end() const noexcept {
        return at_ >= text_.size();
    }

    void skip() noexcept {
        while (!at_end() && is_separator(text_[at_])) {
            ++at_;
        }
    }

    // True when another argument follows: something that is neither a command nor the end.
    bool more() {
        skip();
        return !at_end() && !is_command(text_[at_]);
    }

    bool number(float& out) {
        skip();
        if (at_end()) {
            return false;
        }
        const char* begin = text_.data() + at_;
        const char* end = text_.data() + text_.size();
        const auto parsed = std::from_chars(begin, end, out);
        if (parsed.ec != std::errc{} || parsed.ptr == begin || !std::isfinite(out)) {
            return false;
        }
        at_ = static_cast<std::size_t>(parsed.ptr - text_.data());
        return true;
    }

    bool point(PathDataPoint& out, bool relative) {
        float x = 0.0f;
        float y = 0.0f;
        if (!number(x) || !number(y)) {
            invalid_ = true;
            return false;
        }
        out = relative ? PathDataPoint{current_.x + x, current_.y + y} : PathDataPoint{x, y};
        return true;
    }

    void add(const PathDataCommand& command) {
        switch (command.kind) {
        case PathDataCommandKind::move_to:
            current_ = command.p0;
            subpath_start_ = command.p0;
            subpath_open_ = true;
            prev_cubic_ = false;
            prev_quad_ = false;
            break;
        case PathDataCommandKind::line_to:
            current_ = command.p0;
            prev_cubic_ = false;
            prev_quad_ = false;
            break;
        case PathDataCommandKind::quad_to:
            quad_control_ = command.p0;
            current_ = command.p1;
            prev_quad_ = true;
            prev_cubic_ = false;
            break;
        case PathDataCommandKind::cubic_to:
            cubic_control_ = command.p1;
            current_ = command.p2;
            prev_cubic_ = true;
            prev_quad_ = false;
            break;
        case PathDataCommandKind::close:
            current_ = subpath_start_;
            subpath_open_ = false;
            prev_cubic_ = false;
            prev_quad_ = false;
            break;
        }
        commands_.push_back(command);
    }

    bool invalidate(PathDataParseResult& result) {
        result.invalid = true;
        return false;
    }

    bool emit(char command, PathDataParseResult& result) {
        const bool relative = command >= 'a' && command <= 'z';
        const char upper = relative ? static_cast<char>(command - 'a' + 'A') : command;
        invalid_ = false;
        switch (upper) {
        case 'M': {
            PathDataPoint p;
            if (!point(p, relative)) {
                return invalidate(result);
            }
            add(PathDataCommand{PathDataCommandKind::move_to, p, {}, {}});
            while (more()) {
                if (!point(p, relative)) {
                    return invalidate(result);
                }
                add(PathDataCommand{PathDataCommandKind::line_to, p, {}, {}});
            }
            break;
        }
        case 'L': {
            while (more()) {
                PathDataPoint p;
                if (!point(p, relative)) {
                    return invalidate(result);
                }
                add(PathDataCommand{PathDataCommandKind::line_to, p, {}, {}});
            }
            break;
        }
        case 'H': {
            while (more()) {
                float x = 0.0f;
                if (!number(x)) {
                    return invalidate(result);
                }
                add(PathDataCommand{PathDataCommandKind::line_to,
                                    {relative ? current_.x + x : x, current_.y},
                                    {},
                                    {}});
            }
            break;
        }
        case 'V': {
            while (more()) {
                float y = 0.0f;
                if (!number(y)) {
                    return invalidate(result);
                }
                add(PathDataCommand{PathDataCommandKind::line_to,
                                    {current_.x, relative ? current_.y + y : y},
                                    {},
                                    {}});
            }
            break;
        }
        case 'C': {
            while (more()) {
                PathDataCommand c;
                c.kind = PathDataCommandKind::cubic_to;
                if (!point(c.p0, relative) || !point(c.p1, relative) || !point(c.p2, relative)) {
                    return invalidate(result);
                }
                add(c);
            }
            break;
        }
        case 'S': {
            while (more()) {
                PathDataCommand c;
                c.kind = PathDataCommandKind::cubic_to;
                c.p0 = prev_cubic_ ? PathDataPoint{2.0f * current_.x - cubic_control_.x,
                                                   2.0f * current_.y - cubic_control_.y}
                                   : current_;
                if (!point(c.p1, relative) || !point(c.p2, relative)) {
                    return invalidate(result);
                }
                add(c);
            }
            break;
        }
        case 'Q': {
            while (more()) {
                PathDataCommand c;
                c.kind = PathDataCommandKind::quad_to;
                if (!point(c.p0, relative) || !point(c.p1, relative)) {
                    return invalidate(result);
                }
                add(c);
            }
            break;
        }
        case 'T': {
            while (more()) {
                PathDataCommand c;
                c.kind = PathDataCommandKind::quad_to;
                c.p0 = prev_quad_ ? PathDataPoint{2.0f * current_.x - quad_control_.x,
                                                  2.0f * current_.y - quad_control_.y}
                                  : current_;
                if (!point(c.p1, relative)) {
                    return invalidate(result);
                }
                add(c);
            }
            break;
        }
        case 'Z':
            if (subpath_open_) {
                add(PathDataCommand{PathDataCommandKind::close, {}, {}, {}});
            }
            break;
        default:
            return invalidate(result);
        }
        if (invalid_) {
            return invalidate(result);
        }
        return true;
    }

    std::string_view text_;
    std::size_t at_ = 0;
    std::vector<PathDataCommand> commands_;
    PathDataPoint current_;
    PathDataPoint subpath_start_;
    PathDataPoint cubic_control_;
    PathDataPoint quad_control_;
    bool subpath_open_ = false;
    bool prev_cubic_ = false;
    bool prev_quad_ = false;
    bool invalid_ = false;
};

} // namespace

PathDataParseResult path_data_from_text(std::string_view text) {
    Parser parser(text);
    return parser.run();
}

float path_data_length(const PathDataValue& value) noexcept {
    constexpr int kSteps = 32;
    PathDataPoint current{};
    PathDataPoint start{};
    float length = 0.0F;
    const auto to = [&](float x, float y) {
        length += std::hypot(x - current.x, y - current.y);
        current = {x, y};
    };
    for (const PathDataCommand& command : value.commands) {
        switch (command.kind) {
        case PathDataCommandKind::move_to:
            current = start = command.p0;
            break;
        case PathDataCommandKind::line_to:
            to(command.p0.x, command.p0.y);
            break;
        case PathDataCommandKind::quad_to:
        case PathDataCommandKind::cubic_to: {
            const PathDataPoint from = current;
            const bool quad = command.kind == PathDataCommandKind::quad_to;
            for (int i = 1; i <= kSteps; ++i) {
                const float t = static_cast<float>(i) / kSteps;
                const float u = 1.0F - t;
                const float a = quad ? u * u : u * u * u;
                const float b = quad ? 2.0F * u * t : 3.0F * u * u * t;
                const float c = quad ? t * t : 3.0F * u * t * t;
                const float d = quad ? 0.0F : t * t * t;
                to(a * from.x + b * command.p0.x + c * command.p1.x + d * command.p2.x,
                   a * from.y + b * command.p0.y + c * command.p1.y + d * command.p2.y);
            }
            break;
        }
        case PathDataCommandKind::close:
            to(start.x, start.y);
            break;
        }
    }
    return std::isfinite(length) ? length : 0.0F;
}

} // namespace tessera::ui::style
