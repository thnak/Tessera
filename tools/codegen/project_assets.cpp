// SPDX-License-Identifier: MIT

// The `assets` object readers of `tessera.json`. See project_assets.hpp.

#include "project_assets.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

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

// The ceiling of each `ui.limits` key. The defaults are the front end's (jsx-subset-v1.md section
// 15); a project may raise one, but only within these bounds. `maxNestingDepth` is the one that
// matters for safety: the parser recurses per nesting level, so a config that raised it without a
// bound could push a legal-size project past the stack and crash the build (#1504). The others are
// bounded so no single limit can turn a run into an unbounded allocation or traversal.
struct LimitBound {
    std::string_view key;
    std::size_t* target;
    std::size_t maximum;
};

std::size_t limit_maximum(std::string_view key) {
    if (key == "maxFileBytes") {
        return 16 * 1024 * 1024;
    }
    if (key == "maxTokens") {
        return 4 * 1024 * 1024;
    }
    if (key == "maxNestingDepth") {
        return 4096;
    }
    if (key == "maxDiagnostics") {
        return 10000;
    }
    return 1024; // maxComponents
}

// Reads the optional `ui.limits` object: each key is an integer greater than 0 that replaces the
// compiled-in default of the front end limit it names (jsx-subset-v1.md section 15). A wrong type,
// zero, a negative value, a value above the key's ceiling or an unknown key is an error rather than
// a silently ignored setting.
bool read_ui_limits(const tessera::harness::JsonValue& config, ProjectIdentity& identity,
                    std::string& why) {
    const tessera::harness::JsonValue* ui = config.find("ui");
    const tessera::harness::JsonValue* limits = ui != nullptr ? ui->find("limits") : nullptr;
    if (limits == nullptr || limits->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue::Object* entries = limits->as_object();
    if (entries == nullptr) {
        why = "`ui.limits` must be an object";
        return false;
    }
    const LimitBound known[] = {
        {"maxFileBytes", &identity.limits.max_file_bytes, limit_maximum("maxFileBytes")},
        {"maxTokens", &identity.limits.max_tokens, limit_maximum("maxTokens")},
        {"maxNestingDepth", &identity.limits.max_nesting_depth, limit_maximum("maxNestingDepth")},
        {"maxDiagnostics", &identity.limits.max_diagnostics, limit_maximum("maxDiagnostics")},
        {"maxComponents", &identity.limits.max_components, limit_maximum("maxComponents")}};
    for (const auto& [key, value] : *entries) {
        const LimitBound* bound = nullptr;
        for (const auto& candidate : known) {
            if (candidate.key == key) {
                bound = &candidate;
            }
        }
        if (bound == nullptr) {
            why = "`ui.limits." + std::string(key) + "` is not a front end limit";
            return false;
        }
        const std::optional<std::int64_t> number = value.as_integer();
        if (!number || *number <= 0) {
            why = "`ui.limits." + std::string(key) + "` must be an integer greater than 0";
            return false;
        }
        if (static_cast<std::uint64_t>(*number) > bound->maximum) {
            why = "`ui.limits." + std::string(key) + "` is " + std::to_string(*number) +
                  ", above its ceiling of " + std::to_string(bound->maximum) +
                  " (the compiler must not be asked to recurse or allocate without bound)";
            return false;
        }
        *bound->target = static_cast<std::size_t>(*number);
    }
    return true;
}

// Reads the optional `ui.cost` object: `largeRecordBytes` and `largeRecordFields` are integers of 0
// or more that replace the limits of the cost warnings (compiler-diagnostics-v1.md section 3.2); 0
// turns that check off. A wrong type, a negative value or an unknown key is an error, like
// `ui.limits`.
bool read_ui_cost(const tessera::harness::JsonValue& config, ProjectIdentity& identity,
                  std::string& why) {
    const tessera::harness::JsonValue* ui = config.find("ui");
    const tessera::harness::JsonValue* cost = ui != nullptr ? ui->find("cost") : nullptr;
    if (cost == nullptr || cost->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue::Object* entries = cost->as_object();
    if (entries == nullptr) {
        why = "`ui.cost` must be an object";
        return false;
    }
    for (const auto& [key, value] : *entries) {
        std::size_t* target = key == "largeRecordBytes"    ? &identity.cost_record_bytes
                              : key == "largeRecordFields" ? &identity.cost_record_fields
                                                           : nullptr;
        if (target == nullptr) {
            why = "`ui.cost." + std::string(key) + "` is not a cost limit";
            return false;
        }
        const std::optional<std::int64_t> number = value.as_integer();
        if (!number || *number < 0) {
            why = "`ui.cost." + std::string(key) + "` must be an integer of 0 or more";
            return false;
        }
        *target = static_cast<std::size_t>(*number);
    }
    return true;
}

// Reads the optional `ui.hooks` object (project-config-v1.md): `allowed` is the list of hooks the
// project may call (empty is valid and allows none) and `strict` turns a call outside the list into
// an error (default true) rather than a warning. A config without `ui.hooks` is unrestricted, so
// older projects keep compiling.
bool read_ui_hooks(const tessera::harness::JsonValue& config, ProjectIdentity& identity,
                   std::string& why) {
    const tessera::harness::JsonValue* ui = config.find("ui");
    const tessera::harness::JsonValue* hooks = ui != nullptr ? ui->find("hooks") : nullptr;
    if (hooks == nullptr || hooks->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue::Object* entries = hooks->as_object();
    if (entries == nullptr) {
        why = "`ui.hooks` must be an object";
        return false;
    }
    for (const tessera::harness::JsonValue::Member& member : *entries) {
        if (member.first == "allowed") {
            const tessera::harness::JsonValue::Array* list = member.second.as_array();
            if (list == nullptr) {
                why = "`ui.hooks.allowed` must be an array of hook names";
                return false;
            }
            identity.hooks_allowed.clear();
            for (const tessera::harness::JsonValue& entry : *list) {
                const std::optional<std::string_view> name = entry.as_string();
                if (!name || name->empty()) {
                    why = "every `ui.hooks.allowed` entry must be a non-empty string";
                    return false;
                }
                if (std::ranges::find(identity.hooks_allowed, *name) ==
                    identity.hooks_allowed.end()) {
                    identity.hooks_allowed.emplace_back(*name);
                }
            }
            identity.has_hooks_allowed = true;
        } else if (member.first == "strict") {
            const std::optional<bool> strict = member.second.as_bool();
            if (!strict) {
                why = "`ui.hooks.strict` must be true or false";
                return false;
            }
            identity.hooks_strict = *strict;
        } else {
            why = "`ui.hooks." + std::string(member.first) + "` is not a hook setting";
            return false;
        }
    }
    if (!identity.has_hooks_allowed) {
        why = "`ui.hooks.allowed` is required when `ui.hooks` is present";
        return false;
    }
    return true;
}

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

bool read_font_packs(const tessera::harness::JsonValue& config, std::vector<std::string>& out,
                     std::string& why) {
    const tessera::harness::JsonValue* assets = assets_object(config);
    const tessera::harness::JsonValue* entry =
        assets != nullptr ? assets->find("fontPack") : nullptr;
    if (entry == nullptr || entry->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue::Array* list = entry->as_array();
    const std::size_t count = list != nullptr ? list->size() : 1;
    for (std::size_t i = 0; i < count; ++i) {
        const tessera::harness::JsonValue& item = list != nullptr ? (*list)[i] : *entry;
        const std::optional<std::string_view> value = item.as_string();
        std::string path;
        if (!value || value->empty()) {
            why = "`assets.fontPack` must be a project-relative path or an array of them";
            return false;
        }
        if (!normalize_project_path(*value, path, why)) {
            why = "`assets.fontPack` " + why;
            return false;
        }
        out.push_back(std::move(path));
    }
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
