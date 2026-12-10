// SPDX-License-Identifier: MIT

// Reading and validating the identity fields of `tessera.json` (docs/specs/app-identity-v1.md).

#include "app_identity.hpp"
#include "icon_probe.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace tessera::identity {
namespace {

namespace fs = std::filesystem;
using harness::JsonValue;

constexpr std::array<std::string_view, 12> kKnownAppKeys{
    "name",        "version", "entry", "namespace", "targets",     "renderer",
    "displayName", "icon",    "id",    "publisher", "description", "categories"};

constexpr std::size_t kMaxDisplayNameCodePoints = 64;
constexpr std::size_t kMaxPublisherCodePoints = 100;
constexpr std::size_t kMaxDescriptionCodePoints = 200;
constexpr std::size_t kMaxWindowTitleCodePoints = 128;
constexpr std::size_t kMaxCategories = 3;

void add(std::vector<Diagnostic>& out, Severity severity, std::string code, std::string field,
         std::string message) {
    out.push_back(Diagnostic{severity, std::move(code), std::move(field), std::move(message)});
}

// Reads `object[key]` as a string. Returns false (and reports) on a wrong type; `present` says
// whether the key held a non-null value.
bool read_text(const JsonValue& object, std::string_view key, std::string_view field,
               std::string_view code, std::vector<Diagnostic>& out, std::string& value,
               bool& present) {
    present = false;
    const JsonValue* node = object.find(key);
    if (node == nullptr || node->is_null()) {
        return true;
    }
    const std::optional<std::string_view> text = node->as_string();
    if (!text) {
        add(out, Severity::Error, std::string(code), std::string(field), "must be a string");
        return false;
    }
    present = true;
    value = std::string(*text);
    return true;
}

// Free text: non-empty, bounded, no control character, no surrounding whitespace.
bool check_free_text(const std::string& value, std::string_view field, std::string_view code,
                     std::size_t max_code_points, std::vector<Diagnostic>& out) {
    std::string why;
    if (value.empty()) {
        why = "must not be empty (omit the field to use the default)";
    } else if (code_point_count(value) > max_code_points) {
        why = "is longer than " + std::to_string(max_code_points) + " characters";
    } else if (has_control_character(value)) {
        why = "must not contain a control character or a line break";
    } else if (value.front() == ' ' || value.back() == ' ') {
        why = "must not start or end with a space";
    }
    if (why.empty()) {
        return true;
    }
    add(out, Severity::Error, std::string(code), std::string(field), std::move(why));
    return false;
}

// A project-relative POSIX path with the given lowercase extension.
bool check_asset_path(std::string_view path, std::string_view extension, std::string_view field,
                      std::vector<Diagnostic>& out) {
    std::string why;
    const bool absolute = !path.empty() && (path.front() == '/' || path.front() == '\\' ||
                                            (path.size() > 1 && path[1] == ':'));
    if (path.empty() || path.size() > 1024) {
        why = "must be a non-empty project-relative path";
    } else if (absolute || path.find('\\') != std::string_view::npos) {
        why = "must be a project-relative path with `/` separators, not an absolute or "
              "backslash path";
    } else if (path == "." || path == ".." || path.starts_with("../") ||
               path.find("/../") != std::string_view::npos || path.ends_with("/..") ||
               path.find("//") != std::string_view::npos || path.starts_with("./") ||
               path.find("/./") != std::string_view::npos) {
        why = "must not contain a `.`, `..` or empty segment";
    } else {
        std::string lower(path);
        std::transform(lower.begin(), lower.end(), lower.begin(), [](char c) {
            return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        });
        if (!lower.ends_with(extension)) {
            why = "must name a `" + std::string(extension) + "` file";
        }
    }
    if (why.empty()) {
        return true;
    }
    add(out, Severity::Error, "TESSERA_APP_ICON_PATH", std::string(field), std::move(why));
    return false;
}

void read_icon(const JsonValue& app, AppIdentity& identity, std::vector<Diagnostic>& out) {
    const JsonValue* node = app.find("icon");
    if (node == nullptr || node->is_null()) {
        return;
    }
    if (const std::optional<std::string_view> path = node->as_string(); path) {
        if (check_asset_path(*path, ".svg", "app.icon", out)) {
            identity.icon.svg = std::string(*path);
        }
        return;
    }
    const JsonValue::Object* members = node->as_object();
    if (members == nullptr) {
        add(out, Severity::Error, "TESSERA_APP_ICON_PATH", "app.icon",
            "must be a path string or an object { \"svg\": path, \"raster\": { size: path } }");
        return;
    }
    for (const JsonValue::Member& member : *members) {
        if (member.first != "svg" && member.first != "raster") {
            add(out, Severity::Error, "TESSERA_APP_UNKNOWN_FIELD", "app.icon." + member.first,
                "unknown field; the icon object has `svg` and `raster`");
        }
    }
    const JsonValue* svg = node->find("svg");
    const std::optional<std::string_view> svg_path =
        svg != nullptr ? svg->as_string() : std::nullopt;
    if (!svg_path) {
        add(out, Severity::Error, "TESSERA_APP_ICON_PATH", "app.icon.svg",
            "is required: the SVG master every other size is rendered from");
    } else if (check_asset_path(*svg_path, ".svg", "app.icon.svg", out)) {
        identity.icon.svg = std::string(*svg_path);
    }
    const JsonValue* raster = node->find("raster");
    if (raster == nullptr || raster->is_null()) {
        return;
    }
    const JsonValue::Object* sizes = raster->as_object();
    if (sizes == nullptr) {
        add(out, Severity::Error, "TESSERA_APP_ICON_SIZE_KEY", "app.icon.raster",
            "must be an object mapping a pixel size to a PNG path");
        return;
    }
    for (const JsonValue::Member& entry : *sizes) {
        const std::string field = "app.icon.raster." + entry.first;
        std::uint32_t size = 0;
        const auto [end, error] =
            std::from_chars(entry.first.data(), entry.first.data() + entry.first.size(), size);
        if (error != std::errc() || end != entry.first.data() + entry.first.size() ||
            !is_icon_size(size)) {
            std::string allowed;
            for (const std::uint32_t value : kIconSizes) {
                allowed += allowed.empty() ? "" : ", ";
                allowed += std::to_string(value);
            }
            add(out, Severity::Error, "TESSERA_APP_ICON_SIZE_KEY", field,
                "is not an icon size; use one of " + allowed);
            continue;
        }
        const std::optional<std::string_view> path = entry.second.as_string();
        if (!path) {
            add(out, Severity::Error, "TESSERA_APP_ICON_PATH", field, "must be a path string");
        } else if (check_asset_path(*path, ".png", field, out)) {
            identity.icon.raster.push_back(RasterOverride{size, std::string(*path)});
        }
    }
    std::sort(identity.icon.raster.begin(), identity.icon.raster.end(),
              [](const RasterOverride& a, const RasterOverride& b) { return a.size < b.size; });
    if (!identity.icon.raster.empty() && identity.icon.svg.empty()) {
        add(out, Severity::Error, "TESSERA_APP_ICON_PATH", "app.icon.raster",
            "overrides need the `svg` master: sizes without an override are rendered from it");
    }
}

void read_categories(const JsonValue& app, AppIdentity& identity, std::vector<Diagnostic>& out) {
    const JsonValue* node = app.find("categories");
    if (node == nullptr || node->is_null()) {
        identity.categories = {"Utility"};
        return;
    }
    const JsonValue::Array* entries = node->as_array();
    if (entries == nullptr || entries->empty() || entries->size() > kMaxCategories) {
        add(out, Severity::Error, "TESSERA_APP_CATEGORY_UNKNOWN", "app.categories",
            "must be an array of 1 to " + std::to_string(kMaxCategories) +
                " category names: " + category_names());
        return;
    }
    for (const JsonValue& entry : *entries) {
        const std::optional<std::string_view> name = entry.as_string();
        if (!name || find_category(*name) == nullptr) {
            add(out, Severity::Error, "TESSERA_APP_CATEGORY_UNKNOWN", "app.categories",
                "`" + (name ? std::string(*name) : std::string("<not a string>")) +
                    "` is not a category; use one of " + category_names());
            continue;
        }
        if (std::find(identity.categories.begin(), identity.categories.end(), *name) !=
            identity.categories.end()) {
            add(out, Severity::Error, "TESSERA_APP_CATEGORY_DUPLICATE", "app.categories",
                "`" + std::string(*name) + "` is listed twice");
            continue;
        }
        identity.categories.emplace_back(*name);
    }
}

} // namespace

ParseResult read_app_identity(const JsonValue& root) {
    ParseResult result;
    AppIdentity& identity = result.identity;
    std::vector<Diagnostic>& out = result.diagnostics;

    const JsonValue* app = root.find("app");
    if (app == nullptr || !app->is_object()) {
        add(out, Severity::Error, "TESSERA_APP_MISSING", "app",
            "tessera.json needs an `app` object");
        return result;
    }
    for (const JsonValue::Member& member : *app->as_object()) {
        if (std::find(kKnownAppKeys.begin(), kKnownAppKeys.end(), member.first) ==
            kKnownAppKeys.end()) {
            add(out, Severity::Error, "TESSERA_APP_UNKNOWN_FIELD", "app." + member.first,
                "unknown field (the schema is strict); the fields of `app` are in "
                "docs/specs/project-config-v1.md and docs/specs/app-identity-v1.md");
        }
    }

    bool present = false;
    read_text(*app, "name", "app.name", "TESSERA_APP_FIELD_MISSING", out, identity.name, present);
    if (!present) {
        add(out, Severity::Error, "TESSERA_APP_FIELD_MISSING", "app.name", "is required");
    }
    read_text(*app, "namespace", "app.namespace", "TESSERA_APP_FIELD_MISSING", out, identity.ns,
              present);
    if (!present) {
        add(out, Severity::Error, "TESSERA_APP_FIELD_MISSING", "app.namespace", "is required");
    }
    std::string version_text;
    read_text(*app, "version", "app.version", "TESSERA_APP_VERSION_INVALID", out, version_text,
              present);
    if (!present) {
        add(out, Severity::Error, "TESSERA_APP_VERSION_INVALID", "app.version", "is required");
    } else if (!parse_semver(version_text, identity.version)) {
        add(out, Severity::Error, "TESSERA_APP_VERSION_INVALID", "app.version",
            "`" + version_text + "` is not a SemVer version (MAJOR.MINOR.PATCH)");
    }

    // displayName
    if (read_text(*app, "displayName", "app.displayName", "TESSERA_APP_DISPLAY_NAME_INVALID", out,
                  identity.display_name, present) &&
        present) {
        identity.display_name_defaulted = false;
        check_free_text(identity.display_name, "app.displayName",
                        "TESSERA_APP_DISPLAY_NAME_INVALID", kMaxDisplayNameCodePoints, out);
    } else if (!present) {
        identity.display_name = default_display_name(identity.name);
    }
    // id
    if (read_text(*app, "id", "app.id", "TESSERA_APP_ID_INVALID", out, identity.id, present) &&
        present) {
        identity.id_defaulted = false;
        std::string why;
        if (!is_valid_app_id(identity.id, &why)) {
            add(out, Severity::Error, "TESSERA_APP_ID_INVALID", "app.id",
                "`" + identity.id + "` is not a valid application id: " + why);
        }
    } else if (!present) {
        identity.id = default_app_id(identity.ns);
        add(out, Severity::Warning, "TESSERA_APP_ID_DEFAULTED", "app.id",
            "not set: using the placeholder `" + identity.id +
                "`; set a reverse-DNS id you own before shipping to a store");
    }
    // publisher and description are optional free text
    if (read_text(*app, "publisher", "app.publisher", "TESSERA_APP_PUBLISHER_INVALID", out,
                  identity.publisher, present) &&
        present) {
        check_free_text(identity.publisher, "app.publisher", "TESSERA_APP_PUBLISHER_INVALID",
                        kMaxPublisherCodePoints, out);
    }
    if (read_text(*app, "description", "app.description", "TESSERA_APP_DESCRIPTION_INVALID", out,
                  identity.description, present) &&
        present) {
        check_free_text(identity.description, "app.description", "TESSERA_APP_DESCRIPTION_INVALID",
                        kMaxDescriptionCodePoints, out);
    }
    read_categories(*app, identity, out);
    read_icon(*app, identity, out);

    // window.title defaults to the display name.
    identity.window_title = identity.display_name;
    if (const JsonValue* window = root.find("window"); window != nullptr && window->is_object()) {
        std::string title;
        if (read_text(*window, "title", "window.title", "TESSERA_APP_WINDOW_TITLE_INVALID", out,
                      title, present) &&
            present &&
            check_free_text(title, "window.title", "TESSERA_APP_WINDOW_TITLE_INVALID",
                            kMaxWindowTitleCodePoints, out)) {
            identity.window_title = std::move(title);
        }
    }
    return result;
}

void check_icon_files(const AppIdentity& identity, const fs::path& root,
                      std::vector<Diagnostic>& diagnostics) {
    const auto read = [&](const std::string& relative) -> std::optional<std::string> {
        std::ifstream in(root / fs::path(relative), std::ios::binary);
        if (!in) {
            return std::nullopt;
        }
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    };
    if (!identity.icon.svg.empty()) {
        const std::optional<std::string> text = read(identity.icon.svg);
        if (!text) {
            add(diagnostics, Severity::Error, "TESSERA_APP_ICON_MISSING", "app.icon",
                "the SVG master `" + identity.icon.svg + "` does not exist under the project root");
        } else if (const SvgProbe probe = probe_svg(*text); !probe.ok) {
            add(diagnostics, Severity::Error, "TESSERA_APP_ICON_DECODE", "app.icon",
                "`" + identity.icon.svg + "`: " + probe.why);
        } else if (!probe.square()) {
            add(diagnostics, Severity::Error, "TESSERA_APP_ICON_ASPECT", "app.icon",
                "`" + identity.icon.svg + "` is " + probe.describe() +
                    ", not square: an app icon must have a 1:1 aspect ratio (use a square "
                    "viewBox)");
        }
    }
    for (const RasterOverride& entry : identity.icon.raster) {
        const std::string field = "app.icon.raster." + std::to_string(entry.size);
        const std::optional<std::string> bytes = read(entry.path);
        if (!bytes) {
            add(diagnostics, Severity::Error, "TESSERA_APP_ICON_MISSING", field,
                "the PNG `" + entry.path + "` does not exist under the project root");
            continue;
        }
        const PngProbe probe = probe_png(*bytes);
        if (!probe.ok) {
            add(diagnostics, Severity::Error, "TESSERA_APP_ICON_DECODE", field,
                "`" + entry.path + "` is not a PNG file");
        } else if (probe.width != probe.height) {
            add(diagnostics, Severity::Error, "TESSERA_APP_ICON_ASPECT", field,
                "`" + entry.path + "` is " + std::to_string(probe.width) + "x" +
                    std::to_string(probe.height) + ", not square");
        } else if (probe.width != entry.size) {
            add(diagnostics, Severity::Error, "TESSERA_APP_ICON_RASTER_SIZE", field,
                "`" + entry.path + "` is " + std::to_string(probe.width) + "x" +
                    std::to_string(probe.height) + " but is listed as " +
                    std::to_string(entry.size) + "x" + std::to_string(entry.size));
        }
    }
}

} // namespace tessera::identity
