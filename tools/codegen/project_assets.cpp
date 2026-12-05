// SPDX-License-Identifier: MIT

// The `assets` object readers of `tessera.json`. See project_assets.hpp.

#include "project_assets.hpp"
#include "tessera/ui/style/theme_asset.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {
namespace {

const tessera::harness::JsonValue* assets_object(const tessera::harness::JsonValue& config) {
    const tessera::harness::JsonValue* assets = config.find("assets");
    if (assets == nullptr || assets->is_null() || !assets->is_object()) {
        return nullptr;
    }
    return assets;
}

} // namespace

bool normalize_project_path(std::string_view raw, std::string& out, std::string& why) {
    if (raw.empty()) {
        why = "must be a non-empty project-relative path";
        return false;
    }
    std::string path(raw);
    std::replace(path.begin(), path.end(), '\\', '/');
    const bool absolute = path.front() == '/' || (path.size() > 1 && path[1] == ':');
    const bool escapes = path == ".." || path == "." || path.starts_with("../") ||
                         path.find("/../") != std::string::npos || path.ends_with("/..");
    if (absolute || escapes) {
        why = "`" + path + "` must be a project-relative path";
        return false;
    }
    out = std::move(path);
    return true;
}

bool read_asset_path(const tessera::harness::JsonValue& config, std::string_view key,
                     std::string& out, std::string& why) {
    const tessera::harness::JsonValue* assets = assets_object(config);
    if (assets == nullptr) {
        return true;
    }
    const tessera::harness::JsonValue* entry = assets->find(key);
    if (entry == nullptr || entry->is_null()) {
        return true;
    }
    const std::optional<std::string_view> value = entry->as_string();
    if (!value || value->empty()) {
        why = "`assets." + std::string(key) + "` must be a non-empty project-relative path";
        return false;
    }
    std::string path;
    if (!normalize_project_path(*value, path, why)) {
        why = "`assets." + std::string(key) + "` " + why;
        return false;
    }
    out = std::move(path);
    return true;
}

bool read_image_roots(const tessera::harness::JsonValue& config, std::vector<std::string>& out,
                      std::string& why) {
    const tessera::harness::JsonValue* assets = assets_object(config);
    if (assets == nullptr) {
        return true;
    }
    const tessera::harness::JsonValue* images = assets->find("images");
    if (images == nullptr || images->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue::Array* list = images->as_array();
    if (list == nullptr) {
        why = "`assets.images` must be an array of project-relative paths";
        return false;
    }
    for (const tessera::harness::JsonValue& entry : *list) {
        const std::optional<std::string_view> value = entry.as_string();
        std::string path;
        if (!value || !normalize_project_path(*value, path, why)) {
            why = "`assets.images` entry " + why;
            return false;
        }
        out.push_back(std::move(path));
    }
    return true;
}

bool read_asset_limit(const tessera::harness::JsonValue& config, std::string_view key,
                      std::uint64_t& out, std::string& why) {
    const tessera::harness::JsonValue* assets = assets_object(config);
    if (assets == nullptr) {
        return true;
    }
    const tessera::harness::JsonValue* entry = assets->find(key);
    if (entry == nullptr || entry->is_null()) {
        return true;
    }
    if (!entry->is_number()) {
        why = "`assets." + std::string(key) + "` must be a non-negative integer";
        return false;
    }
    const std::optional<std::int64_t> value = entry->as_integer();
    if (!value || *value < 0) {
        why = "`assets." + std::string(key) + "` must be a non-negative integer";
        return false;
    }
    out = static_cast<std::uint64_t>(*value);
    return true;
}

bool read_theme_pins(const tessera::harness::JsonValue& config, ProjectIdentity& identity,
                     std::string& why) {
    const tessera::harness::JsonValue* assets = assets_object(config);
    const tessera::harness::JsonValue* pins =
        assets != nullptr ? assets->find("themePins") : nullptr;
    if (pins == nullptr || pins->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue::Object* members = pins->as_object();
    if (members == nullptr) {
        why = "`assets.themePins` must be an object of theme id: version pin";
        return false;
    }
    for (const tessera::harness::JsonValue::Member& member : *members) {
        const std::optional<std::string_view> text = member.second.as_string();
        if (!text || !tessera::ui::style::is_theme_version_pin(*text)) {
            why = "`assets.themePins." + member.first +
                  "` must be MAJOR, MAJOR.MINOR or MAJOR.MINOR.PATCH";
            return false;
        }
        identity.theme_pins.push_back(ThemePinSpec{member.first, std::string(*text)});
    }
    return true;
}

} // namespace tessera::compiler::codegen::cli::internal
