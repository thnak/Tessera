// SPDX-License-Identifier: MIT

// The string methods of a mock script. Case mapping is ASCII and order is byte order.

#include "mock/interpreter.hpp"
#include "mock/text.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::dev::mock {
namespace {

using jsx::Expr;

void ascii_case(std::string& text, bool upper) {
    for (char& c : text) {
        if (upper && c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        } else if (!upper && c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
}

std::string joined(const std::vector<std::string>& parts, std::size_t first, std::size_t last) {
    std::string out;
    for (std::size_t i = first; i < last; ++i) {
        out += parts[i];
    }
    return out;
}

} // namespace

std::vector<std::string> characters(const std::string& text) {
    std::vector<std::string> out;
    for (const char c : text) {
        if (out.empty() || (static_cast<unsigned char>(c) & 0xC0U) != 0x80U) {
            out.emplace_back();
        }
        out.back().push_back(c);
    }
    return out;
}

Value Interpreter::string_method(const Expr& at, const std::string& text, const std::string& name,
                                 std::span<const Value> args) {
    charge(at, 1 + text.size() / 64);
    const auto text_arg = [&](std::size_t index) { return to_text(at, arg(args, index)); };
    if (name == "toUpperCase" || name == "toLowerCase") {
        std::string out = text;
        ascii_case(out, name == "toUpperCase");
        return Value(std::move(out));
    }
    if (name == "trim" || name == "trimStart" || name == "trimEnd") {
        std::string_view out = text;
        if (name != "trimEnd") {
            out.remove_prefix(std::min(out.find_first_not_of(kSpace), out.size()));
        }
        if (name != "trimStart" && !out.empty()) {
            const std::size_t last = out.find_last_not_of(kSpace);
            out = out.substr(0, last == std::string_view::npos ? 0 : last + 1);
        }
        return Value(std::string(out));
    }
    if (name == "includes") {
        return Value(text.find(text_arg(0)) != std::string::npos);
    }
    if (name == "startsWith") {
        return Value(text.starts_with(text_arg(0)));
    }
    if (name == "endsWith") {
        return Value(text.ends_with(text_arg(0)));
    }
    if (name == "localeCompare") { // byte order: the same on every machine
        const int order = text.compare(text_arg(0));
        return Value(order < 0 ? -1.0 : order > 0 ? 1.0 : 0.0);
    }
    if (name == "concat") {
        std::string out = text;
        for (std::size_t i = 0; i < args.size(); ++i) {
            out += text_arg(i);
        }
        return text_value(at, std::move(out));
    }
    if (name == "split") {
        auto out = make_array();
        if (args.empty()) {
            out->items.emplace_back(text);
            return Value(std::move(out));
        }
        const std::string separator = text_arg(0);
        if (separator.empty()) {
            for (std::string& point : characters(text)) {
                out->items.emplace_back(std::move(point));
            }
        } else {
            std::size_t from = 0;
            for (std::size_t found = text.find(separator); found != std::string::npos;
                 found = text.find(separator, from)) {
                out->items.emplace_back(text.substr(from, found - from));
                from = found + separator.size();
            }
            out->items.emplace_back(text.substr(from));
        }
        if (out->items.size() > kMaxItems) {
            fail(at, "an array is longer than 100000");
        }
        charge(at, out->items.size());
        return Value(std::move(out));
    }
    if (name == "replace" || name == "replaceAll") {
        const std::string from = text_arg(0);
        const std::string to = text_arg(1);
        std::string out;
        std::size_t done = 0;
        for (std::size_t found = text.find(from); found != std::string::npos && !from.empty();
             found = text.find(from, done)) {
            out.append(text, done, found - done).append(to);
            done = found + from.size();
            if (name == "replace" || out.size() > kMaxText) {
                break;
            }
        }
        out.append(text, done);
        return text_value(at, std::move(out));
    }
    const std::vector<std::string> points = characters(text);
    const std::size_t size = points.size();
    if (name == "indexOf") {
        const std::size_t found = text.find(text_arg(0));
        return Value(found == std::string::npos
                         ? -1.0
                         : static_cast<double>(characters(text.substr(0, found)).size()));
    }
    if (name == "slice" || name == "substring") {
        double first_index = args.empty() ? 0.0 : to_number(at, args[0]);
        double last_index = args.size() > 1 ? to_number(at, args[1]) : static_cast<double>(size);
        if (name == "substring") {
            first_index = std::max(first_index, 0.0);
            last_index = std::max(last_index, 0.0);
            if (first_index > last_index) {
                std::swap(first_index, last_index);
            }
        }
        const std::size_t first = position(first_index, size);
        return Value(joined(points, first, std::max(first, position(last_index, size))));
    }
    if (name == "charAt" || name == "at") {
        double index = args.empty() ? 0.0 : std::trunc(to_number(at, args[0]));
        index += index < 0.0 && name == "at" ? static_cast<double>(size) : 0.0;
        if (index >= 0.0 && index < static_cast<double>(size)) {
            return Value(points[static_cast<std::size_t>(index)]);
        }
        return name == "at" ? Value() : Value(std::string());
    }
    if (name == "repeat" || name == "padStart" || name == "padEnd") {
        const double count = to_number(at, arg(args, 0));
        if (!(count >= 0.0 && count <= static_cast<double>(kMaxText))) {
            fail(at, "`" + name + "` takes a count of at most 1 MiB");
        }
        const auto wanted = static_cast<std::size_t>(count);
        if (name == "repeat") {
            if (!text.empty() && wanted > kMaxText / text.size()) {
                fail(at, "a string is longer than 1 MiB");
            }
            std::string out;
            for (std::size_t i = 0; i < wanted; ++i) {
                out += text;
            }
            return text_value(at, std::move(out));
        }
        const std::vector<std::string> fill = characters(args.size() > 1 ? text_arg(1) : " ");
        std::string pad;
        for (std::size_t i = size; i < wanted && !fill.empty() && pad.size() <= kMaxText; ++i) {
            pad += fill[(i - size) % fill.size()];
        }
        return text_value(at, name == "padStart" ? pad + text : text + pad);
    }
    fail(at, "`." + name + "` is not a string method a mock has");
}

} // namespace tessera::dev::mock
