// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/harness/json_parse.hpp"

#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <string_view>

// The key set of a default-locale catalog file (docs/specs/i18n-v1.md section 8.1: JSON, one flat
// object of message id -> ICU pattern). The compiler checks `t("key")` literals against it
// (store-i18n-shims-v1.md section 4.2). Only the ids are read here; patterns are validated by the
// catalog build.
namespace tessera::compiler::codegen::cli::internal {

[[nodiscard]] inline std::expected<std::set<std::string>, std::string>
parse_catalog_keys(std::string_view text) {
    const auto parsed = harness::parse_json(text);
    if (!parsed) {
        return std::unexpected("not valid JSON (offset " + std::to_string(parsed.error().offset) +
                               ")");
    }
    const harness::JsonValue::Object* members = parsed->as_object();
    if (members == nullptr) {
        return std::unexpected("a catalog is one JSON object of message id -> pattern");
    }
    std::set<std::string> keys;
    for (const auto& member : *members) {
        if (!member.second.is_string()) {
            return std::unexpected("message `" + member.first + "` is not a string pattern");
        }
        keys.insert(member.first);
    }
    return keys;
}

[[nodiscard]] inline std::expected<std::set<std::string>, std::string>
load_catalog_keys(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::unexpected("cannot be read");
    }
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return parse_catalog_keys(text);
}

} // namespace tessera::compiler::codegen::cli::internal
