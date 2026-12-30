// SPDX-License-Identifier: MIT

// The config reading of the shared folder loader (project_load.hpp): the listed texts plus
// `tessera.json` become a `LoadedProject`. The filesystem walk is in project_load.cpp.

#include "project_assets.hpp"
#include "project_identity.hpp"
#include "project_load.hpp"
#include "regenerate_catalog.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/schema/project_files.hpp"

#include <algorithm>
#include <utility>

namespace tessera::compiler::codegen::cli {
namespace {

namespace harness = tessera::harness;
namespace internal = tessera::compiler::codegen::cli::internal;
namespace schema = tessera::schema;

ProjectLoadError refusal(std::string_view code, std::string message) {
    return ProjectLoadError{std::string(code), std::move(message)};
}

ProjectLoadError config_error(std::string why) {
    return ProjectLoadError{"TESSERA_PROJECT_CONFIG", "tessera.json: " + std::move(why)};
}

// The active theme id of a theme asset text: its `start` when that names a theme the asset
// defines, else `default`, else the first theme -- the Studio's rule (`themeOf`), so the canvas
// and a host loader open on the same theme. A malformed asset keeps `default`; the engine
// reports the refusal where it parses the asset.
std::string theme_start_id(std::string_view text) {
    const auto parsed = harness::parse_json(text);
    if (!parsed || !parsed->is_object()) {
        return "default";
    }
    const harness::JsonValue* themes = parsed->find("themes");
    std::vector<std::string> ids;
    if (themes != nullptr && themes->is_object()) {
        for (const auto& member : *themes->as_object()) {
            ids.push_back(member.first);
        }
    }
    std::string start = "default";
    if (const harness::JsonValue* node = parsed->find("start");
        node != nullptr && node->is_string()) {
        start = std::string(*node->as_string());
    }
    if (ids.empty() || std::find(ids.begin(), ids.end(), start) != ids.end()) {
        return start;
    }
    return ids.front();
}

} // namespace

std::expected<LoadedProject, ProjectLoadError>
project_from_files(const std::vector<std::pair<std::string, std::string>>& files,
                   std::string_view config_text, std::string_view salt_override) {
    if (config_text.empty()) {
        return std::unexpected(
            refusal("TESSERA_PROJECT_NO_CONFIG",
                    "the project has no tessera.json, so it names no entry file"));
    }
    const auto parsed = harness::parse_json(config_text);
    if (!parsed || !parsed->is_object()) {
        return std::unexpected(config_error("not valid JSON"));
    }

    // Entry and salt through the driver's own readers, so a malformed field fails here with the
    // driver's words instead of being read leniently by a second copy.
    internal::ProjectIdentity identity;
    identity.salt = std::string(salt_override);
    std::string why;
    if (!internal::read_packages(*parsed, identity, why)) {
        return std::unexpected(config_error(why));
    }
    std::string theme_error;
    if (!internal::read_asset_path(*parsed, "theme", identity.theme, theme_error)) {
        return std::unexpected(config_error(theme_error));
    }
    std::string i18n_error;
    if (!internal::read_i18n(*parsed, identity, i18n_error)) {
        return std::unexpected(config_error(i18n_error));
    }

    const harness::JsonValue* app = parsed->find("app");
    const auto app_string = [&](const char* key) -> std::optional<std::string> {
        const harness::JsonValue* node = app != nullptr ? app->find(key) : nullptr;
        const std::optional<std::string_view> value =
            node != nullptr ? node->as_string() : std::nullopt;
        if (!value || value->empty()) {
            return std::nullopt;
        }
        return std::string(*value);
    };
    const std::optional<std::string> entry = app_string("entry");
    if (!entry) {
        return std::unexpected(config_error(
            "`app.entry` is required and must be a non-empty string: it names the entry file"));
    }
    // Normalized the way every other path in the project is spelled: POSIX, no leading `./`.
    std::string entry_path;
    {
        std::string read_why;
        if (!internal::normalize_project_path(*entry, entry_path, read_why)) {
            return std::unexpected(config_error("`app.entry` " + read_why));
        }
    }
    if (identity.salt.empty()) {
        const std::optional<std::string> name = app_string("namespace");
        if (!name) {
            return std::unexpected(config_error(
                "`app.namespace` is required and must be a non-empty string: it is the id salt"));
        }
        identity.salt = *name;
    }

    std::string out_dir = "generated";
    if (const harness::JsonValue* codegen = parsed->find("codegen");
        codegen != nullptr && codegen->is_object()) {
        if (const harness::JsonValue* node = codegen->find("outDir");
            node != nullptr && node->is_string() && !node->as_string()->empty()) {
            out_dir = std::string(*node->as_string());
        }
    }

    // The facts the listing needs before it can classify: the theme path is the asset kind, and
    // the font/image lists are the asset kind too. Read them leniently here (classification only;
    // the strict readers above already judged the fields the preview consumes).
    std::vector<std::string> assets;
    if (const harness::JsonValue* node = parsed->find("assets");
        node != nullptr && node->is_object()) {
        for (const char* key : {"fonts", "images"}) {
            if (const harness::JsonValue* list = node->find(key);
                list != nullptr && list->is_array()) {
                for (const harness::JsonValue& item : *list->as_array()) {
                    if (item.is_string()) {
                        assets.emplace_back(*item.as_string());
                    }
                }
            }
        }
    }
    const schema::ProjectFileContext context{identity.theme, assets};

    LoadedProject loaded;
    loaded.salt = identity.salt;
    loaded.out_dir = out_dir;
    for (const auto& package : identity.packages) {
        loaded.owned.packages.emplace_back(package.name, package.root);
    }

    const auto text_of = [&](std::string_view path) -> const std::string* {
        for (const auto& [candidate, text] : files) {
            if (candidate == path) {
                return &text;
            }
        }
        return nullptr;
    };

    for (const auto& [path, text] : files) {
        const schema::ProjectFileKind kind = schema::classify_project_file(path, context);
        switch (kind) {
        case schema::ProjectFileKind::Source:
            loaded.owned.sources.emplace_back(path, text);
            break;
        case schema::ProjectFileKind::Style:
            loaded.owned.stylesheets.emplace_back(path, text);
            break;
        case schema::ProjectFileKind::Theme:
            break; // the theme text rides ProjectInput below, not the owned sources
        default:
            break;
        }
    }

    // The by-value extras ProjectInput views: services, theme and the default catalog.
    std::string services;
    if (const std::string* text = text_of("ui/services.json"); text != nullptr && !text->empty()) {
        services = *text;
    }
    std::string theme_text;
    std::string theme_id;
    if (!identity.theme.empty()) {
        if (const std::string* text = text_of(identity.theme); text != nullptr) {
            theme_text = *text;
            theme_id = theme_start_id(theme_text);
        }
    }
    std::string catalog;
    std::string catalog_path;
    {
        const std::string dir = identity.catalog_dir.empty() ? "locales" : identity.catalog_dir;
        const std::string locale =
            identity.default_locale.empty() ? "en-US" : identity.default_locale;
        catalog_path = dir + "/" + locale + ".json";
        if (const std::string* text = text_of(catalog_path); text != nullptr) {
            catalog = *text;
        } else {
            catalog_path.clear();
        }
    }

    loaded.owned.entry = entry_path;
    loaded.owned.services_manifest = std::move(services);
    loaded.owned.catalog = std::move(catalog);
    loaded.owned.catalog_locale =
        identity.default_locale.empty() ? std::string("en-US") : identity.default_locale;
    loaded.owned.preview_catalog.clear();
    loaded.owned.preview_locale.clear();

    loaded.theme_text = std::move(theme_text);
    loaded.theme_id = std::move(theme_id);
    loaded.catalog_path = std::move(catalog_path);
    return loaded;
}

ProjectInput LoadedProject::input() const {
    source_views.clear();
    stylesheet_views.clear();
    package_views.clear();
    for (const auto& [path, text] : owned.sources) {
        source_views.push_back(ProjectFile{path, text});
    }
    for (const auto& [path, text] : owned.stylesheets) {
        stylesheet_views.push_back(ProjectFile{path, text});
    }
    for (const auto& [name, root] : owned.packages) {
        package_views.push_back(ProjectPackage{name, root});
    }
    ProjectInput project;
    project.sources = source_views;
    project.stylesheets = stylesheet_views;
    project.entry = owned.entry;
    project.services_manifest = owned.services_manifest;
    project.catalog = owned.catalog;
    project.catalog_locale = owned.catalog_locale;
    project.theme_asset = theme_text;
    project.theme_id = theme_id;
    project.catalog_path = catalog_path;
    project.preview_catalog = owned.preview_catalog;
    project.preview_locale = owned.preview_locale;
    project.packages = package_views;
    return project;
}

} // namespace tessera::compiler::codegen::cli
