// SPDX-License-Identifier: MIT

// The folder loader every host preview surface shares (see the header). It walks nothing twice:
// `load_project_folder` does the filesystem walk once and hands the texts to `project_from_files`,
// which is also what the MCP server calls per tool, so the config reading below is the only copy.

#include "project_assets.hpp"
#include "project_identity.hpp"
#include "project_load.hpp"
#include "project_load_packages.hpp"
#include "regenerate_catalog.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/schema/project_files.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <utility>

namespace tessera::compiler::codegen::cli {
namespace {

namespace fs = std::filesystem;
namespace harness = tessera::harness;
namespace internal = tessera::compiler::codegen::cli::internal;
namespace schema = tessera::schema;

ProjectLoadError refusal(std::string_view code, std::string message) {
    return ProjectLoadError{std::string(code), std::move(message)};
}

ProjectLoadError config_error(std::string why) {
    return ProjectLoadError{"TESSERA_PROJECT_CONFIG", "tessera.json: " + std::move(why)};
}

std::optional<std::string> read_text(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// True when `target` is `root` or lies under it. Both are canonical, so a `..` or a link cannot
// make a path look inside while pointing outside (the MCP walk's rule, issue #1484).
bool inside(const fs::path& root, const fs::path& target) {
    auto root_it = root.begin();
    auto target_it = target.begin();
    for (; root_it != root.end(); ++root_it, ++target_it) {
        if (target_it == target.end() || *root_it != *target_it) {
            return false;
        }
    }
    return true;
}

struct WalkedFile {
    std::string path; // project-relative POSIX
    std::uint64_t size = 0;
    bool link = false;   // a symbolic link: listed, never followed, never read
    bool pinned = false; // judged Other by the walk (link or pruned dir): never promoted
};

struct Walk {
    fs::path canonical_root;
    std::vector<WalkedFile> files;
    std::vector<std::string> package_roots; // skipped: read on import (project_load_packages)
};

std::optional<ProjectLoadError> walk(Walk& state, const fs::path& directory,
                                     const std::string& prefix) {
    std::error_code error;
    std::vector<fs::directory_entry> entries;
    for (fs::directory_iterator it(directory, error), end; !error && it != end;
         it.increment(error)) {
        entries.push_back(*it);
    }
    if (error) {
        return refusal(schema::kPathEscapeCode, "a directory of the project cannot be listed");
    }
    std::sort(entries.begin(), entries.end(),
              [](const fs::directory_entry& a, const fs::directory_entry& b) {
                  return a.path().filename().generic_string() <
                         b.path().filename().generic_string();
              });
    for (const fs::directory_entry& entry : entries) {
        const std::string name = entry.path().filename().generic_string();
        const std::string relative = prefix.empty() ? name : prefix + "/" + name;
        if (auto bad = schema::check_project_path(relative)) {
            return refusal(bad->code, bad->message);
        }
        const fs::file_status link_status = entry.symlink_status(error);
        if (error) {
            return refusal(schema::kPathEscapeCode, "`" + relative + "` cannot be inspected");
        }
        if (fs::is_symlink(link_status)) {
            const fs::path target = fs::weakly_canonical(entry.path(), error);
            if (error || !inside(state.canonical_root, target)) {
                return refusal(schema::kPathEscapeCode,
                               "`" + relative +
                                   "` is a symbolic link that leaves the project root");
            }
            // Inside the root, but never followed: listed and never read.
            state.files.push_back(WalkedFile{relative, 0, true, true});
        } else if (fs::is_directory(link_status)) {
            if (schema::is_pruned_directory(name) ||
                std::find(state.package_roots.begin(), state.package_roots.end(), relative) !=
                    state.package_roots.end()) {
                state.files.push_back(WalkedFile{relative, 0, false, true});
            } else if (auto bad = walk(state, entry.path(), relative)) {
                return bad;
            }
        } else if (fs::is_regular_file(link_status)) {
            const std::uintmax_t size = entry.file_size(error);
            state.files.push_back(
                WalkedFile{relative, error ? 0 : static_cast<std::uint64_t>(size), false, false});
        }
        if (state.files.size() > schema::kMaxProjectFiles) {
            return refusal(schema::kFileLimitCode, "the project has more than " +
                                                       std::to_string(schema::kMaxProjectFiles) +
                                                       " files");
        }
    }
    return std::nullopt;
}

// Reads one listed regular file back, re-validating confinement first: a link swapped in since
// the walk is caught here, so a path the walk judged plain can never smuggle a read outside.
std::expected<std::string, ProjectLoadError>
read_listed(const fs::path& root, const fs::path& canonical_root, const WalkedFile& file) {
    if (file.link) {
        return std::unexpected(refusal(schema::kPathEscapeCode,
                                       "`" + file.path + "` is a symbolic link and is not read"));
    }
    std::error_code error;
    const fs::path target = fs::weakly_canonical(root / fs::path(file.path), error);
    if (error || !inside(canonical_root, target) || !fs::is_regular_file(target, error) || error) {
        return std::unexpected(
            refusal(schema::kPathEscapeCode, "`" + file.path + "` cannot be read inside the root"));
    }
    std::optional<std::string> text = read_text(target);
    if (!text) {
        return std::unexpected(
            refusal(schema::kPathEscapeCode, "`" + file.path + "` cannot be read"));
    }
    return std::move(*text);
}

// The default-locale catalog `project_from_files` reads, by the same defaults.
std::string catalog_file(const internal::ProjectIdentity& identity) {
    return (identity.catalog_dir.empty() ? std::string("locales") : identity.catalog_dir) + "/" +
           (identity.default_locale.empty() ? std::string("en-US") : identity.default_locale) +
           ".json";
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

// The package roots and the message catalog `tessera.json` names, read before the walk so it can
// skip the former and read the latter. A config that cannot be read here names neither; the load
// below reports why.
internal::ProjectIdentity early_identity(const fs::path& root) {
    std::error_code error;
    const fs::path config = root / "tessera.json";
    if (!fs::is_regular_file(fs::symlink_status(config, error)) ||
        fs::file_size(config, error) > schema::kMaxProjectFileBytes || error) {
        return {};
    }
    const std::optional<std::string> text = read_text(config);
    if (!text) {
        return {};
    }
    const auto parsed = harness::parse_json(*text);
    internal::ProjectIdentity identity;
    std::string why;
    if (!parsed || !parsed->is_object() || !internal::read_packages(*parsed, identity, why) ||
        !internal::read_i18n(*parsed, identity, why)) {
        return {};
    }
    return identity;
}

} // namespace

std::filesystem::path default_packages_dir() {
    if (const char* env = std::getenv("TESSERA_PACKAGES_DIR"); env != nullptr && *env != '\0') {
        return env;
    }
#if defined(TESSERA_DEFAULT_PACKAGES_DIR)
    return TESSERA_DEFAULT_PACKAGES_DIR;
#else
    return {};
#endif
}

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

std::expected<LoadedProject, ProjectLoadError>
load_project_folder(const fs::path& root, std::string_view salt_override,
                    const fs::path& packages_dir) {
    std::error_code error;
    Walk state;
    state.canonical_root = fs::canonical(root, error);
    if (error) {
        return std::unexpected(refusal(schema::kPathEscapeCode, "the project root cannot be read"));
    }
    const internal::ProjectIdentity early = early_identity(root);
    const std::vector<internal::PackageRootSpec>& packages = early.packages;
    for (const internal::PackageRootSpec& package : packages) {
        state.package_roots.push_back(package.root);
    }
    if (auto bad = walk(state, root, {})) {
        return std::unexpected(*bad);
    }
    std::sort(state.files.begin(), state.files.end(),
              [](const WalkedFile& a, const WalkedFile& b) { return a.path < b.path; });

    // The config first, through the walk's own verdict: only a regular, in-root tessera.json is
    // read, never by path alone (a symlink there must not read outside the root).
    const WalkedFile* config = nullptr;
    for (const WalkedFile& file : state.files) {
        if (file.path == "tessera.json" && !file.link &&
            file.size <= schema::kMaxProjectFileBytes) {
            config = &file;
            break;
        }
    }
    if (config == nullptr) {
        return std::unexpected(
            refusal("TESSERA_PROJECT_NO_CONFIG",
                    "the project has no tessera.json, so it names no entry file"));
    }
    auto config_text = read_listed(root, state.canonical_root, *config);
    if (!config_text) {
        return std::unexpected(config_text.error());
    }

    // Classify with the same lenient asset facts the listing uses, then enforce the shared
    // limits over readable files before reading any of them.
    std::string theme;
    std::vector<std::string> assets;
    {
        const auto parsed = harness::parse_json(*config_text);
        if (parsed && parsed->is_object()) {
            std::string ignored;
            (void)internal::read_asset_path(*parsed, "theme", theme, ignored);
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
        }
    }
    const schema::ProjectFileContext context{theme, assets};
    std::vector<schema::ProjectFileEntry> judged;
    judged.reserve(state.files.size());
    for (const WalkedFile& file : state.files) {
        const schema::ProjectFileKind kind =
            file.pinned ? schema::ProjectFileKind::Other
                        : schema::classify_project_file(file.path, context);
        judged.push_back(schema::ProjectFileEntry{file.path, file.size, kind});
    }
    if (auto bad = schema::check_project_limits(judged)) {
        return std::unexpected(refusal(bad->code, bad->message));
    }

    std::vector<std::pair<std::string, std::string>> texts;
    texts.reserve(state.files.size());
    for (const WalkedFile& file : state.files) {
        const schema::ProjectFileKind kind =
            file.pinned ? schema::ProjectFileKind::Other
                        : schema::classify_project_file(file.path, context);
        const bool wanted = schema::is_readable(kind) || file.path == "ui/services.json" ||
                            (file.path == catalog_file(early) &&
                             file.size <= schema::kMaxProjectFileBytes);
        if (!wanted || file.link) {
            continue;
        }
        auto text = read_listed(root, state.canonical_root, file);
        if (!text) {
            return std::unexpected(text.error());
        }
        texts.emplace_back(file.path, std::move(*text));
    }
    if (auto bad = internal::load_package_closure(
            root, packages, packages_dir.empty() ? default_packages_dir() : packages_dir, texts)) {
        return std::unexpected(*bad);
    }
    return project_from_files(texts, *config_text, salt_override);
}

} // namespace tessera::compiler::codegen::cli
