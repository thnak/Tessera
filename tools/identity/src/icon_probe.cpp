// SPDX-License-Identifier: MIT

#include "icon_probe.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::identity {
namespace {

bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == ',';
}

// Decimal number with an optional `px` unit; any other unit is refused. Not from_chars: the
// floating-point overload is missing from some libc++ versions the NDK ships.
bool parse_number(std::string_view text, double& out, bool allow_px) {
    std::size_t pos = 0;
    while (pos < text.size() && is_space(text[pos]) && text[pos] != ',') {
        ++pos;
    }
    bool negative = false;
    if (pos < text.size() && (text[pos] == '-' || text[pos] == '+')) {
        negative = text[pos] == '-';
        ++pos;
    }
    double value = 0.0;
    bool digits = false;
    while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') {
        value = value * 10.0 + (text[pos++] - '0');
        digits = true;
    }
    if (pos < text.size() && text[pos] == '.') {
        ++pos;
        double scale = 0.1;
        while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') {
            value += (text[pos++] - '0') * scale;
            scale *= 0.1;
            digits = true;
        }
    }
    if (!digits) {
        return false;
    }
    std::string_view rest = text.substr(pos);
    while (!rest.empty() && is_space(rest.back())) {
        rest.remove_suffix(1);
    }
    if (!rest.empty() && !(allow_px && rest == "px")) {
        return false;
    }
    out = negative ? -value : value;
    return true;
}

// The attribute list of the first `<svg` start tag outside a comment.
bool root_tag(std::string_view text, std::string_view& attributes) {
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t lt = text.find('<', pos);
        if (lt == std::string_view::npos) {
            return false;
        }
        if (text.substr(lt).starts_with("<!--")) {
            const std::size_t end = text.find("-->", lt + 4);
            if (end == std::string_view::npos) {
                return false;
            }
            pos = end + 3;
            continue;
        }
        if (text.substr(lt).starts_with("<svg") && lt + 4 < text.size() &&
            (is_space(text[lt + 4]) || text[lt + 4] == '>')) {
            char quote = 0;
            for (std::size_t i = lt + 4; i < text.size(); ++i) {
                const char c = text[i];
                if (quote != 0) {
                    quote = c == quote ? 0 : quote;
                } else if (c == '"' || c == '\'') {
                    quote = c;
                } else if (c == '>') {
                    attributes = text.substr(lt + 4, i - lt - 4);
                    return true;
                }
            }
            return false;
        }
        pos = lt + 1;
    }
    return false;
}

bool attribute(std::string_view attributes, std::string_view name, std::string_view& value) {
    std::size_t pos = 0;
    while (pos < attributes.size()) {
        const std::size_t at = attributes.find(name, pos);
        if (at == std::string_view::npos) {
            return false;
        }
        const bool boundary = at == 0 || is_space(attributes[at - 1]);
        std::size_t cursor = at + name.size();
        while (cursor < attributes.size() && is_space(attributes[cursor])) {
            ++cursor;
        }
        if (boundary && cursor < attributes.size() && attributes[cursor] == '=') {
            ++cursor;
            while (cursor < attributes.size() && is_space(attributes[cursor])) {
                ++cursor;
            }
            if (cursor < attributes.size() &&
                (attributes[cursor] == '"' || attributes[cursor] == '\'')) {
                const char quote = attributes[cursor];
                const std::size_t end = attributes.find(quote, cursor + 1);
                if (end != std::string_view::npos) {
                    value = attributes.substr(cursor + 1, end - cursor - 1);
                    return true;
                }
            }
        }
        pos = at + 1;
    }
    return false;
}

} // namespace

bool SvgProbe::square() const noexcept {
    return std::fabs(width - height) <= 0.005 * std::fmax(width, height);
}

std::string SvgProbe::describe() const {
    const auto trim = [](double v) {
        std::string s = std::to_string(v);
        while (s.size() > 1 && s.back() == '0') {
            s.pop_back();
        }
        if (!s.empty() && s.back() == '.') {
            s.pop_back();
        }
        return s;
    };
    return trim(width) + " x " + trim(height);
}

SvgProbe probe_svg(std::string_view text) {
    SvgProbe probe;
    std::string_view attributes;
    if (!root_tag(text, attributes)) {
        probe.why = "is not an SVG document (no <svg> root element)";
        return probe;
    }
    std::string_view value;
    if (attribute(attributes, "viewBox", value)) {
        std::vector<double> numbers;
        std::size_t pos = 0;
        while (pos < value.size() && numbers.size() < 5) {
            while (pos < value.size() && is_space(value[pos])) {
                ++pos;
            }
            std::size_t end = pos;
            while (end < value.size() && !is_space(value[end])) {
                ++end;
            }
            if (end == pos) {
                break;
            }
            double number = 0.0;
            if (!parse_number(value.substr(pos, end - pos), number, false)) {
                probe.why = "has a viewBox that is not four numbers";
                return probe;
            }
            numbers.push_back(number);
            pos = end;
        }
        if (numbers.size() != 4 || !(numbers[2] > 0.0) || !(numbers[3] > 0.0)) {
            probe.why = "has a viewBox that is not four numbers with a positive size";
            return probe;
        }
        probe.width = numbers[2];
        probe.height = numbers[3];
        probe.ok = true;
        return probe;
    }
    std::string_view w;
    std::string_view h;
    if (attribute(attributes, "width", w) && attribute(attributes, "height", h) &&
        parse_number(w, probe.width, true) && parse_number(h, probe.height, true) &&
        probe.width > 0.0 && probe.height > 0.0) {
        probe.ok = true;
        return probe;
    }
    probe.why = "has neither a viewBox nor a unitless or px width and height on <svg>";
    return probe;
}

PngProbe probe_png(std::string_view bytes) noexcept {
    static constexpr std::string_view kSignature("\x89PNG\r\n\x1a\n", 8);
    PngProbe probe;
    if (bytes.size() < 24 || bytes.substr(0, 8) != kSignature || bytes.substr(12, 4) != "IHDR") {
        return probe;
    }
    const auto be32 = [&](std::size_t at) {
        return (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at])) << 24) |
               (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + 1])) << 16) |
               (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + 2])) << 8) |
               static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + 3]));
    };
    probe.width = be32(16);
    probe.height = be32(20);
    probe.ok = probe.width > 0 && probe.height > 0;
    return probe;
}

} // namespace tessera::identity
