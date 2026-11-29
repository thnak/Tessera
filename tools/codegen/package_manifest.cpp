// SPDX-License-Identifier: MIT

// Package version check (issue #234); see package_manifest.hpp.

#include "add_on_capabilities.hpp"
#include "add_on_load.hpp"
#include "package_manifest.hpp"
#include "tessera/harness/json_parse.hpp"

#include <filesystem>
#include <string>
#include <utility>

namespace tessera::compiler::codegen::cli::internal {
namespace {

bool fail(Outcome& outcome, std::string_view code, const std::string& text) {
    report(outcome, true, "tessera.json:1:1: " + std::string(code) + ": " + text);
    outcome.exit_code = 1;
    return false;
}

} // namespace

std::string manifest_path(std::string_view package_root) {
    return std::string(package_root) + "/tessera-package.json";
}

bool check_package_versions(const ProjectIdentity& identity, Outcome& outcome) {
    for (const PackageRootSpec& package : identity.packages) {
        if (package.version.empty()) {
            continue;
        }
        const std::optional<VersionRequirement> required = parse_requirement(package.version);
        if (!required) {
            return fail(outcome, "TESSERA_PACKAGE_VERSION",
                        "package `" + package.name + "` requires `" + package.version +
                            "`, which is not `X.Y.Z` or `^X.Y.Z`");
        }
        const std::string path = manifest_path(package.root);
        const std::optional<std::string> text =
            read_file(identity.root / std::filesystem::path(path));
        if (!text) {
            return fail(outcome, "TESSERA_PACKAGE_MANIFEST",
                        "package `" + package.name + "` requires " + format(*required) +
                            " but its manifest `" + path + "` cannot be read");
        }
        const auto parsed = tessera::harness::parse_json(*text);
        if (!parsed) {
            return fail(outcome, "TESSERA_PACKAGE_MANIFEST",
                        "`" + path + "` is not valid JSON (offset " +
                            std::to_string(parsed.error().offset) + ")");
        }
        const tessera::harness::JsonValue* name_node = parsed->find("name");
        const tessera::harness::JsonValue* version_node = parsed->find("version");
        const std::optional<std::string_view> name =
            name_node != nullptr ? name_node->as_string() : std::nullopt;
        const std::optional<std::string_view> version =
            version_node != nullptr ? version_node->as_string() : std::nullopt;
        if (!name || !version) {
            return fail(outcome, "TESSERA_PACKAGE_MANIFEST",
                        "`" + path + "` needs a string `name` and a string `version`");
        }
        if (*name != package.name) {
            return fail(outcome, "TESSERA_PACKAGE_MANIFEST",
                        "`" + path + "` names package `" + std::string(*name) +
                            "`, but tessera.json maps it as `" + package.name + "`");
        }
        const std::optional<SemVer> installed = parse_semver(*version);
        if (!installed) {
            return fail(outcome, "TESSERA_PACKAGE_MANIFEST",
                        "`" + path + "` version `" + std::string(*version) + "` is not `X.Y.Z`");
        }
        if (!satisfies(*installed, *required)) {
            return fail(outcome, "TESSERA_PACKAGE_VERSION",
                        "package `" + package.name + "` requires " + format(*required) + " but `" +
                            path + "` provides " + format(*installed));
        }
    }
    // The add-on fields (ADR-082) are validated in the same early stage and capabilities are
    // checked against the application's `permissions`; load_project_contributions (slice 3) reads
    // the manifests again to merge their registries.
    std::vector<LoadedAddOn> add_ons;
    if (!load_add_on_manifests(identity, outcome, add_ons)) {
        return false;
    }
    bool ok = true;
    for (const CapabilityFinding& finding :
         check_add_on_capabilities(add_ons, identity.permissions)) {
        report(outcome, finding.is_error,
               "tessera.json:1:1: " + finding.code + ": " + finding.text);
        if (finding.is_error) {
            outcome.exit_code = 1;
            ok = false;
        }
    }
    return ok;
}

} // namespace tessera::compiler::codegen::cli::internal
