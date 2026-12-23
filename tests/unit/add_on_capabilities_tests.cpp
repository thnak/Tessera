// SPDX-License-Identifier: MIT
//
// Add-on capability checks (ADR-082 slice 6, docs/specs/add-on-manifest-v1.md): the vocabulary of
// permissions-v1, the acceptance rule and the audit-aid wording, on the pure function.

#include "add_on_capabilities.hpp"
#include "tessera/appfw/permission.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

namespace cli = tessera::compiler::codegen::cli::internal;

int failures = 0;

void check(bool condition, std::string_view name) {
    if (!condition) {
        tessera::testing::err() << "FAIL " << name << "\n";
        ++failures;
    }
}

cli::LoadedAddOn add_on(std::vector<std::string> capabilities, bool service, bool native) {
    cli::LoadedAddOn loaded;
    loaded.package = "acme.cam";
    loaded.manifest.capabilities = std::move(capabilities);
    if (service) {
        loaded.manifest.contributes.services = "ui/services.json";
    }
    if (native) {
        loaded.manifest.native.sources = {"native/*.cpp"};
    }
    return loaded;
}

bool has(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

} // namespace

int main() {
    using tessera::appfw::Permission;
    const std::uint64_t camera = tessera::appfw::permission_mask(Permission::Camera);

    check(cli::check_add_on_capabilities({}, 0).empty(), "no add-ons, no findings");
    check(cli::check_add_on_capabilities({add_on({}, true, true)}, 0).empty(),
          "no capabilities, no findings");
    check(cli::check_add_on_capabilities({add_on({"camera"}, true, false)}, camera).empty(),
          "an accepted capability with a service is clean");

    {
        const auto findings =
            cli::check_add_on_capabilities({add_on({"storage"}, true, false)}, camera);
        check(findings.size() == 1 && findings[0].is_error &&
                  findings[0].code == "TESSERA_PACKAGE_CAPABILITY_UNKNOWN" &&
                  has(findings[0].text, "storage") && has(findings[0].text, "file-access"),
              "a name outside the vocabulary is an error naming the valid set");
    }
    {
        const auto findings =
            cli::check_add_on_capabilities({add_on({"camera", "microphone"}, true, true)}, camera);
        check(findings.size() == 1 && findings[0].is_error &&
                  findings[0].code == "TESSERA_ADDON_CAPABILITY_UNGRANTED" &&
                  has(findings[0].text, "microphone") && has(findings[0].text, "service, native") &&
                  has(findings[0].text, "not a sandbox"),
              "an unaccepted capability names the contributions and says audit aid");
    }
    {
        const auto findings =
            cli::check_add_on_capabilities({add_on({"camera"}, false, false)}, camera);
        check(findings.size() == 1 && !findings[0].is_error &&
                  findings[0].code == "TESSERA_ADDON_CAPABILITY_UNUSED",
              "an accepted capability with nothing to use it is a warning");
    }
    check(cli::capability_implying_kinds(add_on({}, false, false).manifest).empty(),
          "stylesheets and components imply nothing");

    if (failures != 0) {
        tessera::testing::err() << "add_on_capabilities: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "add_on_capabilities: ok\n";
    return 0;
}
