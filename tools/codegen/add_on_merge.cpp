// SPDX-License-Identifier: MIT

// Merging add-on services and elements into the project registries (ADR-082 slice 3); see
// add_on_merge.hpp.

#include "add_on_load.hpp"
#include "add_on_merge.hpp"
#include "tessera/compiler/services/manifest.hpp"

#include <algorithm>
#include <filesystem>
#include <string>
#include <utility>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace services = tessera::compiler::services;
namespace fs = std::filesystem;

constexpr std::string_view kApplication = "the application";

bool fail(Outcome& outcome, std::string_view code, const std::string& text) {
    report(outcome, true, "tessera.json:1:1: " + std::string(code) + ": " + text);
    outcome.exit_code = 1;
    return false;
}

std::string provider_text(const std::string& provider) {
    return provider.empty() ? std::string(kApplication) : "package `" + provider + "`";
}

// The registries under construction, with the provider of each entry (empty: the application) so a
// collision can name both sides.
class Merge {
public:
    Merge(const ProjectIdentity& identity, Outcome& outcome, ProjectContributions& out)
        : identity_(identity),
          outcome_(outcome),
          out_(out) {}

    bool project() {
        // A `ui/services.json` symbolic link that leaves the project is refused before the reader
        // opens it (#1475).
        if (!resolve_inside_root(identity_, fs::path("ui") / "services.json")) {
            return fail(outcome_, "TESSERA_SEC_PATH_ESCAPE",
                        "`ui/services.json` resolves outside the project root");
        }
        const auto manifest = services::load_services_manifest(identity_.root);
        if (!manifest) {
            return fail(outcome_, "ui/services.json: " + manifest.error().code,
                        manifest.error().message + " (at " + manifest.error().pointer + ")");
        }
        if (manifest->has_value()) {
            out_.services.emplace();
            for (const services::ManifestService& service : (*manifest)->services) {
                service_owner_.emplace_back();
                out_.services->services.push_back(service);
            }
        }
        const std::optional<fs::path> file =
            resolve_inside_root(identity_, fs::path("ui") / "elements.json");
        if (!file) {
            return fail(outcome_, "TESSERA_SEC_PATH_ESCAPE",
                        "`ui/elements.json` resolves outside the project root");
        }
        const std::optional<std::string> text = read_file(*file);
        if (!text) {
            return true;
        }
        out_.elements_manifest = true;
        auto parsed = parse_elements_manifest(*text);
        if (!parsed) {
            return fail(outcome_, "ui/elements.json: " + parsed.error().code,
                        parsed.error().message);
        }
        element_owner_.assign(parsed->size(), std::string());
        out_.elements = std::move(*parsed);
        return true;
    }

    bool add_on(const LoadedAddOn& add_on) {
        const AddOnContributions& c = add_on.manifest.contributes;
        const std::string base = add_on.root.empty() ? std::string() : add_on.root + "/";
        if (!c.services.empty() && !add_services(add_on, base + c.services)) {
            return false;
        }
        return c.elements.empty() || add_elements(add_on, base + c.elements);
    }

private:
    bool add_services(const LoadedAddOn& add_on, const std::string& path) {
        const std::optional<fs::path> file = resolve_inside_root(identity_, fs::path(path));
        if (!file) {
            return fail(outcome_, "TESSERA_SEC_PATH_ESCAPE",
                        "`" + path + "` resolves outside the project root");
        }
        const std::optional<std::string> text = read_file(*file);
        if (!text) {
            return fail(outcome_, "TESSERA_PACKAGE_CONTRIBUTION_MISSING",
                        "`" + path + "` cannot be read");
        }
        const auto parsed = services::parse_services_manifest(*text);
        if (!parsed) {
            return fail(outcome_, path + ": " + parsed.error().code,
                        parsed.error().message + " (at " + parsed.error().pointer + ")");
        }
        if (!out_.services) {
            out_.services.emplace();
        }
        for (const services::ManifestService& service : parsed->services) {
            if (service.id.starts_with("tessera.")) {
                return fail(outcome_, "TESSERA_PACKAGE_RESERVED_ID",
                            "package `" + add_on.package + "` declares service id `" + service.id +
                                "`, but the `tessera.` namespace is reserved for the framework");
            }
            const auto& known = out_.services->services;
            const auto clash = std::ranges::find_if(known, [&](const services::ManifestService& s) {
                return s.id == service.id || s.name == service.name;
            });
            if (clash != known.end()) {
                const std::string& other =
                    service_owner_[static_cast<std::size_t>(clash - known.begin())];
                return fail(outcome_, "TESSERA_PACKAGE_COLLISION",
                            "service `" + service.name + "` (id `" + service.id +
                                "`) of package `" + add_on.package + "` collides with service `" +
                                clash->name + "` (id `" + clash->id + "`) of " +
                                provider_text(other));
            }
            service_owner_.push_back(add_on.package);
            out_.services->services.push_back(service);
        }
        return true;
    }

    bool add_elements(const LoadedAddOn& add_on, const std::string& path) {
        const std::optional<fs::path> file = resolve_inside_root(identity_, fs::path(path));
        if (!file) {
            return fail(outcome_, "TESSERA_SEC_PATH_ESCAPE",
                        "`" + path + "` resolves outside the project root");
        }
        const std::optional<std::string> text = read_file(*file);
        if (!text) {
            return fail(outcome_, "TESSERA_PACKAGE_CONTRIBUTION_MISSING",
                        "`" + path + "` cannot be read");
        }
        auto parsed = parse_elements_manifest(*text);
        if (!parsed) {
            return fail(outcome_, path + ": " + parsed.error().code, parsed.error().message);
        }
        for (ElementEntry& element : *parsed) {
            const auto clash = std::ranges::find(out_.elements, element.id, &ElementEntry::id);
            if (clash != out_.elements.end()) {
                const std::string& other =
                    element_owner_[static_cast<std::size_t>(clash - out_.elements.begin())];
                return fail(outcome_, "TESSERA_PACKAGE_COLLISION",
                            "element `" + element.id + "` of package `" + add_on.package +
                                "` collides with the element of the same id of " +
                                provider_text(other));
            }
            element_owner_.push_back(add_on.package);
            out_.elements.push_back(std::move(element));
        }
        return true;
    }

    const ProjectIdentity& identity_;
    Outcome& outcome_;
    ProjectContributions& out_;
    std::vector<std::string> service_owner_;
    std::vector<std::string> element_owner_;
};

} // namespace

bool load_project_contributions(const ProjectIdentity& identity, Outcome& outcome,
                                ProjectContributions& out, std::string_view app_asset_manifest) {
    std::vector<LoadedAddOn> add_ons;
    if (!load_add_on_manifests(identity, outcome, add_ons)) {
        return false;
    }
    Merge merge(identity, outcome, out);
    if (!merge.project()) {
        return false;
    }
    return std::ranges::all_of(add_ons,
                               [&](const LoadedAddOn& add_on) { return merge.add_on(add_on); }) &&
           merge_add_on_resources(identity, add_ons, outcome, out.resources, app_asset_manifest);
}

} // namespace tessera::compiler::codegen::cli::internal
