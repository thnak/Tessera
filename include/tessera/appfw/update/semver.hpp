// SPDX-License-Identifier: MIT
//
// SemVer 2.0 precedence, the same order scripts/release_semver.py uses (shared test vectors).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw::update {

struct SemVer {
    std::uint64_t major = 0;
    std::uint64_t minor = 0;
    std::uint64_t patch = 0;
    std::vector<std::string> prerelease;

    // Nothing for text that is not SemVer, longer than 128 bytes, or with a number past 18 digits.
    [[nodiscard]] static std::optional<SemVer> parse(std::string_view text);
    // -1, 0 or 1. Build metadata does not take part.
    [[nodiscard]] int compare(const SemVer& other) const noexcept;
};

} // namespace tessera::appfw::update
