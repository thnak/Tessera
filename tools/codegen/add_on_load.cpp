// SPDX-License-Identifier: MIT

// Add-on manifest loading (ADR-082); see add_on_load.hpp.

#include "add_on_load.hpp"
#include "package_manifest.hpp"

#include <filesystem>
#include <system_error>
#include <utility>

namespace tessera::compiler::codegen::cli::internal {
namespace {

bool fail(Outcome& outcome, std::string_view code, const std::string& text) {
    report(outcome, true, "tessera.json:1:1: " + std::string(code) + ": " + text);
    outcome.exit_code = 1;
    return false;
}

// The first declared contribution path that does not exist under the package root, as
// `field: path`; empty when all exist. `native` globs are not checked in this slice.
std::string missing_path(const std::filesystem::path& package_dir, const AddOnContributions& c) {
    const auto exists = [&](const std::string& path) {
        std::error_code ignored;
        return std::filesystem::exists(package_dir / std::filesystem::path(path), ignored);
    };
    const auto first_missing = [&](std::string_view field, const std::vector<std::string>& paths) {
        for (const std::string& path : paths) {
            if (!exists(path)) {
                return std::string(field) + "` entry `" + path;
            }
        }
        return std::string();
    };
    std::string missing = first_missing("components", c.components);
    if (missing.empty()) {
        missing = first_missing("stylesheets", c.stylesheets);
    }
    if (missing.empty()) {
        missing = first_missing("assets", c.assets);
    }
    const std::pair<std::string_view, const std::string*> singles[] = {
        {"elements", &c.elements}, {"services", &c.services}, {"shaders", &c.shaders}};
    for (const auto& [field, path] : singles) {
        if (missing.empty() && !path->empty() && !exists(*path)) {
            missing = std::string(field) + "` file `" + *path;
        }
    }
    return missing;
}

} // namespace

bool load_add_on_manifests(const ProjectIdentity& identity, Outcome& outcome,
                           std::vector<LoadedAddOn>& out) {
    for (const PackageRootSpec& package : identity.packages) {
        const std::string path = manifest_path(package.root);
        const std::optional<std::string> text =
            read_file(identity.root / std::filesystem::path(path));
        if (!text) {
            continue;
        }
        std::expected<AddOnManifest, ManifestError> parsed = parse_add_on_manifest(*text, path);
        if (!parsed) {
            return fail(outcome, parsed.error().code, parsed.error().message);
        }
        if (!parsed->is_add_on) {
            continue;
        }
        if (parsed->name != package.name) {
            return fail(outcome, "TESSERA_PACKAGE_MANIFEST",
                        "`" + path + "` names package `" + parsed->name +
                            "`, but tessera.json maps it as `" + package.name + "`");
        }
        const std::string missing =
            missing_path(identity.root / std::filesystem::path(package.root), parsed->contributes);
        if (!missing.empty()) {
            return fail(outcome, "TESSERA_PACKAGE_CONTRIBUTION_MISSING",
                        "`" + path + "`: `contributes." + missing + "` does not exist");
        }
        out.push_back(LoadedAddOn{package.name, package.root, std::move(*parsed)});
    }
    return true;
}

} // namespace tessera::compiler::codegen::cli::internal
