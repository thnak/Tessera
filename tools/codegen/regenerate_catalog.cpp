// SPDX-License-Identifier: MIT

#include "catalog_keys.hpp"
#include "regenerate_catalog.hpp"

#include <algorithm>
#include <optional>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace fs = std::filesystem;

// A project-relative directory: not absolute, no drive letter, no `..` component.
bool project_relative(std::string& path) {
    std::replace(path.begin(), path.end(), '\\', '/');
    const bool absolute = path.front() == '/' || (path.size() > 1 && path[1] == ':');
    const bool escapes = path == ".." || path.starts_with("../") ||
                         path.find("/../") != std::string::npos || path.ends_with("/..");
    return !absolute && !escapes;
}

} // namespace

bool read_i18n(const tessera::harness::JsonValue& config, ProjectIdentity& identity,
               std::string& why) {
    identity.catalog_dir = "locales";
    identity.default_locale = "en-US";
    const tessera::harness::JsonValue* i18n = config.find("i18n");
    if (i18n == nullptr || i18n->is_null()) {
        return true;
    }
    if (!i18n->is_object()) {
        why = "`i18n` must be an object";
        return false;
    }
    if (const tessera::harness::JsonValue* dir = i18n->find("catalogDir");
        dir != nullptr && !dir->is_null()) {
        const std::optional<std::string_view> value = dir->as_string();
        std::string path = value ? std::string(*value) : std::string();
        if (path.empty() || !project_relative(path) || path == ".") {
            why = "`i18n.catalogDir` must be a non-empty project-relative directory";
            return false;
        }
        while (path.size() > 1 && path.back() == '/') {
            path.pop_back();
        }
        identity.catalog_dir = std::move(path);
    }
    if (const tessera::harness::JsonValue* locale = i18n->find("defaultLocale");
        locale != nullptr && !locale->is_null()) {
        const std::optional<std::string_view> value = locale->as_string();
        if (!value || value->empty() || value->find_first_of("/\\") != std::string_view::npos ||
            value->find("..") != std::string_view::npos) {
            why = "`i18n.defaultLocale` must be a non-empty locale tag";
            return false;
        }
        identity.default_locale = std::string(*value);
    }
    return true;
}

bool load_catalog_input(const Options& options, const ProjectIdentity& identity, Outcome& outcome,
                        CatalogInput& catalog) {
    fs::path disk;
    if (!options.catalog_path.empty()) {
        catalog.file = options.catalog_path;
        disk = options.base_dir.empty()
                   ? fs::path(options.catalog_path)
                   : fs::path(options.base_dir) / fs::path(options.catalog_path);
    } else if (!identity.catalog_dir.empty()) {
        disk = identity.root / fs::path(identity.catalog_dir) / (identity.default_locale + ".json");
        std::error_code error;
        if (!fs::is_regular_file(disk, error)) {
            return true;
        }
        catalog.file = disk.generic_string();
    } else {
        return true;
    }
    auto keys = load_catalog_keys(disk);
    if (!keys) {
        report(outcome, true, "tessera_codegen: catalog `" + catalog.file + "`: " + keys.error());
        outcome.exit_code = 2;
        return false;
    }
    catalog.keys = std::move(*keys);
    catalog.loaded = true;
    return true;
}

void report_unused_catalog_keys(const Options& options, const CatalogInput& catalog,
                                Outcome& outcome) {
    if (!catalog.loaded) {
        return;
    }
    for (const std::string& key : catalog.keys) {
        if (catalog.used.count(key) != 0) {
            continue;
        }
        report(outcome, options.strict_catalog,
               catalog.file + (options.strict_catalog ? ": error: " : ": warning: ") +
                   "TESSERA_I18N_UNUSED_KEY: catalog key `" + key +
                   "` is not read by any t() call of the compiled sources");
    }
}

} // namespace tessera::compiler::codegen::cli::internal
