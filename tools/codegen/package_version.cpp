// SPDX-License-Identifier: MIT

// Version grammar shared by package manifests (issue #234); see package_version.hpp.

#include "package_version.hpp"

#include <charconv>
#include <string>

namespace tessera::compiler::codegen::cli::internal {
namespace {

// One decimal component: digits only, no sign, no leading zero (except "0"), and small enough that
// a comparison cannot overflow.
bool parse_component(std::string_view text, unsigned& out) {
    if (text.empty() || text.size() > 9 || (text.size() > 1 && text.front() == '0')) {
        return false;
    }
    unsigned value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) {
        return false;
    }
    out = value;
    return true;
}

} // namespace

std::string format(const SemVer& version) {
    return std::to_string(version.major) + "." + std::to_string(version.minor) + "." +
           std::to_string(version.patch);
}

std::string format(const VersionRequirement& requirement) {
    return (requirement.caret ? "^" : "") + format(requirement.version);
}

std::optional<SemVer> parse_semver(std::string_view text) {
    const std::size_t first = text.find('.');
    const std::size_t second = first == std::string_view::npos ? first : text.find('.', first + 1);
    if (second == std::string_view::npos || text.find('.', second + 1) != std::string_view::npos) {
        return std::nullopt;
    }
    SemVer version;
    if (!parse_component(text.substr(0, first), version.major) ||
        !parse_component(text.substr(first + 1, second - first - 1), version.minor) ||
        !parse_component(text.substr(second + 1), version.patch)) {
        return std::nullopt;
    }
    return version;
}

std::optional<VersionRequirement> parse_requirement(std::string_view text) {
    VersionRequirement requirement;
    if (text.starts_with('^')) {
        requirement.caret = true;
        text.remove_prefix(1);
    }
    const std::optional<SemVer> version = parse_semver(text);
    if (!version) {
        return std::nullopt;
    }
    requirement.version = *version;
    return requirement;
}

bool satisfies(const SemVer& installed, const VersionRequirement& required) {
    if (!required.caret) {
        return installed == required.version;
    }
    if (installed.major != required.version.major) {
        return false;
    }
    if (installed.minor != required.version.minor) {
        return installed.minor > required.version.minor;
    }
    return installed.patch >= required.version.patch;
}

} // namespace tessera::compiler::codegen::cli::internal
