// SPDX-License-Identifier: MIT

// Add-on capability checks (ADR-082 section 4); see add_on_capabilities.hpp.

#include "add_on_capabilities.hpp"
#include "tessera/appfw/permission.hpp"

namespace tessera::compiler::codegen::cli::internal {

std::string capability_implying_kinds(const AddOnManifest& manifest) {
    std::string kinds;
    const auto add = [&kinds](std::string_view kind) {
        if (!kinds.empty()) {
            kinds += ", ";
        }
        kinds += kind;
    };
    if (!manifest.contributes.services.empty()) {
        add("service");
    }
    if (!manifest.contributes.shaders.empty()) {
        add("shader");
    }
    if (!manifest.native.sources.empty()) {
        add("native");
    }
    return kinds;
}

std::vector<CapabilityFinding> check_add_on_capabilities(const std::vector<LoadedAddOn>& add_ons,
                                                         std::uint64_t accepted) {
    std::vector<CapabilityFinding> findings;
    for (const LoadedAddOn& add_on : add_ons) {
        const std::string kinds = capability_implying_kinds(add_on.manifest);
        for (const std::string& name : add_on.manifest.capabilities) {
            tessera::appfw::Permission permission = tessera::appfw::Permission::Camera;
            if (!tessera::appfw::permission_from_name(name, permission)) {
                findings.push_back(
                    {true, "TESSERA_PACKAGE_CAPABILITY_UNKNOWN",
                     "add-on `" + add_on.package + "` declares capability `" + name +
                         "`, which is not a permission: camera, microphone, location, "
                         "notifications, photo-library, file-access "
                         "(docs/specs/permissions-v1.md)"});
                continue;
            }
            const bool granted = (accepted & tessera::appfw::permission_mask(permission)) != 0;
            if (!granted) {
                findings.push_back(
                    {true, "TESSERA_ADDON_CAPABILITY_UNGRANTED",
                     "add-on `" + add_on.package + "` declares capability `" + name + "`" +
                         (kinds.empty() ? "" : " (contributes: " + kinds + ")") +
                         " but this application's `permissions` do not list it. Add `" + name +
                         "` to `permissions` to accept it, or drop the package. Capabilities are a "
                         "review and audit aid, not a sandbox: native add-on code runs with the "
                         "application's full rights"});
            } else if (kinds.empty()) {
                findings.push_back({false, "TESSERA_ADDON_CAPABILITY_UNUSED",
                                    "add-on `" + add_on.package + "` declares capability `" + name +
                                        "` but contributes no service, shader or native code that "
                                        "could use it"});
            }
        }
    }
    return findings;
}

} // namespace tessera::compiler::codegen::cli::internal
