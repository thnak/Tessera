// SPDX-License-Identifier: MIT

#include "tessera/appfw/update/semver.hpp"

#include <algorithm>
#include <charconv>

namespace tessera::appfw::update {
namespace {

constexpr std::size_t kMaxVersionBytes = 128;

[[nodiscard]] bool is_digits(std::string_view text) noexcept {
    return !text.empty() && std::ranges::all_of(text, [](char c) { return c >= '0' && c <= '9'; });
}

[[nodiscard]] bool is_identifier(std::string_view text) noexcept {
    return !text.empty() && std::ranges::all_of(text, [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               c == '-';
    });
}

// Splits on '.', returning false for an empty or malformed identifier.
[[nodiscard]] bool split(std::string_view text, std::vector<std::string>& out) {
    for (;;) {
        const std::size_t dot = text.find('.');
        const std::string_view part = text.substr(0, dot);
        if (!is_identifier(part)) {
            return false;
        }
        out.emplace_back(part);
        if (dot == std::string_view::npos) {
            return true;
        }
        text.remove_prefix(dot + 1);
    }
}

[[nodiscard]] bool parse_core(std::string_view text, std::uint64_t& out) noexcept {
    if (!is_digits(text) || text.size() > 18 || (text.size() > 1 && text.front() == '0')) {
        return false;
    }
    return std::from_chars(text.data(), text.data() + text.size(), out).ec == std::errc{};
}

// Numeric identifiers compare as numbers (of any length) and rank below alphanumeric ones.
[[nodiscard]] int compare_identifier(std::string_view left, std::string_view right) noexcept {
    const bool left_number = is_digits(left);
    const bool right_number = is_digits(right);
    if (left_number != right_number) {
        return left_number ? -1 : 1;
    }
    if (left_number) {
        while (left.size() > 1 && left.front() == '0') {
            left.remove_prefix(1);
        }
        while (right.size() > 1 && right.front() == '0') {
            right.remove_prefix(1);
        }
        if (left.size() != right.size()) {
            return left.size() < right.size() ? -1 : 1;
        }
    }
    const int order = left.compare(right);
    return (order > 0) - (order < 0);
}

} // namespace

std::optional<SemVer> SemVer::parse(std::string_view text) {
    if (text.size() > kMaxVersionBytes) {
        return std::nullopt;
    }
    if (const std::size_t plus = text.find('+'); plus != std::string_view::npos) {
        std::vector<std::string> build;
        if (!split(text.substr(plus + 1), build)) {
            return std::nullopt;
        }
        text = text.substr(0, plus);
    }
    SemVer version;
    if (const std::size_t dash = text.find('-'); dash != std::string_view::npos) {
        if (!split(text.substr(dash + 1), version.prerelease)) {
            return std::nullopt;
        }
        text = text.substr(0, dash);
    }
    const std::size_t first = text.find('.');
    const std::size_t second = first == std::string_view::npos ? first : text.find('.', first + 1);
    if (second == std::string_view::npos || !parse_core(text.substr(0, first), version.major) ||
        !parse_core(text.substr(first + 1, second - first - 1), version.minor) ||
        !parse_core(text.substr(second + 1), version.patch)) {
        return std::nullopt;
    }
    return version;
}

int SemVer::compare(const SemVer& other) const noexcept {
    const std::uint64_t left[] = {major, minor, patch};
    const std::uint64_t right[] = {other.major, other.minor, other.patch};
    for (std::size_t i = 0; i < 3; ++i) {
        if (left[i] != right[i]) {
            return left[i] < right[i] ? -1 : 1;
        }
    }
    // A release outranks every pre-release of the same X.Y.Z.
    if (prerelease.empty() != other.prerelease.empty()) {
        return prerelease.empty() ? 1 : -1;
    }
    const std::size_t count = std::min(prerelease.size(), other.prerelease.size());
    for (std::size_t i = 0; i < count; ++i) {
        if (const int order = compare_identifier(prerelease[i], other.prerelease[i]); order != 0) {
            return order;
        }
    }
    if (prerelease.size() == other.prerelease.size()) {
        return 0;
    }
    return prerelease.size() < other.prerelease.size() ? -1 : 1;
}

} // namespace tessera::appfw::update
