// SPDX-License-Identifier: MIT
//
// The interpreter's two trust profiles (ADR-140 section 6, issue #1801). A unit's profile is fixed
// when the host loads it and never widens: the matrix below pins every capability for both rows,
// compile and the instance clamp the host's budget to the row's ceiling, and the stylesheet and
// service paths read the same row instead of asking "is this untrusted?" themselves.

#include "genui_service.hpp"
#include "genui_spike_support.hpp"
#include "genui_trust.hpp"
#include "tessera/compiler/services/manifest_types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace {

using namespace genui_test;
namespace eval = tessera::compiler::eval;
namespace services = tessera::compiler::services;

constexpr std::string_view kPlain = R"tsx(import { useState } from "tessera";
export function Counter() {
  const [n, setN] = useState<int>(0);
  return <View aria-label="Add one" onClick={() => setN(n + 1)}><Text>{`Count ${n}`}</Text></View>;
}
)tsx";

constexpr std::string_view kCard =
    "import { Card } from \"tessera-ui/Card\";\n"
    "export function Probe() { return <Card title=\"t\"><Text>x</Text></Card>; }\n";

constexpr std::string_view kOrders = R"tsx(import { useService } from "tessera";
import { Button } from "tessera-ui/Button";
export function Orders() {
  const book = useService<OrderBook>();
  return <Button label="Add" onPress={() => book.add(1)}><Text>Add</Text></Button>;
}
)tsx";

services::ServicesManifest order_manifest() {
    services::ManifestService book;
    book.id = "demo.book";
    book.name = "OrderBook";
    book.cpp_type = "demo::OrderBook";
    book.header = "demo/book.hpp";
    book.methods.push_back({"add", {{"n", "int"}}, "int"});
    services::ServicesManifest out;
    out.services.push_back(std::move(book));
    return out;
}

class Book final : public gs::HostService {
public:
    [[nodiscard]] std::optional<eval::Value> read(std::string_view) const override {
        return std::nullopt;
    }
    [[nodiscard]] std::uint64_t version(std::string_view) const override {
        return version_;
    }
    std::expected<eval::Value, std::string> call(std::string_view method,
                                                 const std::vector<eval::Value>& args) override {
        if (method != "add" || args.size() != 1 || args[0].as_int() == nullptr) {
            return std::unexpected("bad call");
        }
        total_ += *args[0].as_int();
        ++version_;
        return eval::Value::of_int(total_);
    }

private:
    std::int32_t total_ = 0;
    std::uint64_t version_ = 0;
};

// One unit, one broker, one instance. The broker's profile decides how its calls are authorized;
// the compile profile only decides how the source was loaded.
struct Rig {
    services::ServicesManifest manifest = order_manifest();
    Book book;
    std::unique_ptr<gs::ServiceBroker> broker;
    std::unique_ptr<gs::Instance> instance;
};

Rig make_rig(gs::TrustProfile profile, gs::Grant grant, std::size_t max_calls = 8,
             bool register_service = true) {
    Rig rig;
    grant.max_calls_per_frame = max_calls;
    rig.broker = std::make_unique<gs::ServiceBroker>("conversation/unit", grant);
    if (register_service) {
        rig.broker->register_service("demo.book", rig.book);
    }
    gs::CompileOptions options;
    options.profile = profile;
    options.grant = &rig.manifest;
    auto unit = gs::compile(kOrders, gs::repository_package(), options);
    check(unit.has_value(),
          "the service source compiles: " +
              (unit ? std::string() : unit.error().code + " " + unit.error().detail));
    if (!unit) {
        return rig;
    }
    gs::Instance::Options instance_options;
    instance_options.channel = rig.broker.get();
    rig.instance = std::make_unique<gs::Instance>(*unit, style(), instance_options);
    if (auto failed = rig.instance->build()) {
        check(false, "the service instance builds: " + failed->detail);
    }
    return rig;
}

// Every capability's allowed/denied state, one row per profile. This is the normative matrix from
// ADR-140 section 6; if code and docs drift, this test and docs/design/genui-spike.md disagree.
void test_the_profile_matrix_is_fixed() {
    const gs::TrustPolicy untrusted = gs::policy_for(gs::TrustProfile::Untrusted);
    const gs::TrustPolicy trusted = gs::policy_for(gs::TrustProfile::Trusted);

    // Network.
    check(untrusted.network == gs::NetworkAccess::Denied,
          "untrusted: network is denied unless granted per origin");
    check(trusted.network == gs::NetworkAccess::AppPolicy,
          "trusted: network follows the app policy");

    // Imports and registry components.
    check(!untrusted.package_sources && untrusted.registry_allow_list,
          "untrusted: the registry is the allow list, no package source is lowered");
    check(trusted.package_sources && !trusted.registry_allow_list,
          "trusted: package sources are lowered and the app's own components are allowed");

    // Stylesheets.
    check(untrusted.css_boundary, "untrusted: the sheet attaches at an isolation boundary");
    check(!trusted.css_boundary, "trusted: the sheet is scoped only");
    check(!untrusted.css_imports && !trusted.css_imports,
          "neither profile resolves a stylesheet @import in this host");
    check(!untrusted.css_external_urls && !trusted.css_external_urls,
          "neither profile reaches an external CSS URL (untrusted by profile, trusted by app "
          "policy)");

    // Service calls.
    check(untrusted.services == gs::ServiceAccess::BrokerGrants,
          "untrusted: a per-method broker grant is required");
    check(trusted.services == gs::ServiceAccess::ManifestDirect,
          "trusted: the app's services are used by manifest type");

    // Budgets.
    check(untrusted.budgets == gs::BudgetClass::Strict, "untrusted runs a strict budget class");
    check(trusted.budgets == gs::BudgetClass::Loose, "trusted runs a loose budget class");
    const gs::SandboxLimits strict = gs::strict_limits();
    const gs::SandboxLimits loose = gs::loose_limits();
    check(untrusted.limits.max_source_bytes == strict.max_source_bytes &&
              untrusted.limits.max_handler_steps == strict.max_handler_steps,
          "untrusted runs under the strict budget");
    check(trusted.limits.max_source_bytes == loose.max_source_bytes &&
              trusted.limits.max_handler_steps == loose.max_handler_steps,
          "trusted runs under the loose budget");
    for (const auto& [name, strict_value, loose_value] :
         {std::tuple{"source bytes", strict.max_source_bytes, loose.max_source_bytes},
          std::tuple{"tokens", strict.max_tokens, loose.max_tokens},
          std::tuple{"scene nodes", strict.max_scene_nodes, loose.max_scene_nodes},
          std::tuple{"handler steps", strict.max_handler_steps, loose.max_handler_steps}}) {
        check(strict_value > 0 && loose_value > strict_value,
              std::string("the loose ") + name + " cap is larger and bounded");
    }
    check(loose.max_stage_ns != 0, "the loose budget still carries a stage deadline");
}

// The profile ceiling clamps the host's requested budget at compile and again at run time. A host
// can narrow, never widen.
void test_the_budget_cannot_be_widened() {
    gs::CompileOptions options;
    options.limits.max_source_bytes = 8 * 1024 * 1024;
    options.limits.max_scene_nodes = 1'000'000;
    options.limits.max_handler_steps = 10'000'000;
    auto unit = gs::compile(kPlain, gs::repository_package(), options);
    check(unit.has_value(), "the small source compiles");
    if (!unit) {
        return;
    }
    const gs::SandboxLimits strict = gs::strict_limits();
    check((*unit)->profile == gs::TrustProfile::Untrusted, "the unit stays untrusted");
    check((*unit)->limits.max_source_bytes == strict.max_source_bytes,
          "the compile budget is clamped to the untrusted ceiling");
    check((*unit)->limits.max_scene_nodes == strict.max_scene_nodes,
          "the scene-node ceiling is clamped at load");

    // The same wide request cannot buy an oversized source past the strict byte cap.
    const std::string oversized = "// " + std::string(70 * 1024, 'a') + "\n" + std::string(kPlain);
    auto refused = gs::compile(oversized, gs::repository_package(), options);
    check(!refused.has_value() && refused.error().code == "GENUI_LIMIT_SOURCE_BYTES",
          "an oversized untrusted source is refused even when the host asked for 8 MiB");

    // At run time the instance clamps the host's instance budget the same way.
    gs::Instance::Options instance_options;
    instance_options.limits = gs::loose_limits();
    instance_options.limits.max_scene_nodes = 1'000'000;
    gs::Instance instance(*unit, style(), instance_options);
    check(instance.limits().max_scene_nodes == strict.max_scene_nodes,
          "the instance budget is clamped to the untrusted ceiling");
    check(instance.limits().max_handler_steps == strict.max_handler_steps,
          "the evaluator budget is clamped too");

    // The trusted row keeps the loose ceiling, still bounded.
    options.profile = gs::TrustProfile::Trusted;
    options.limits = gs::loose_limits();
    auto trusted = gs::compile(kPlain, gs::repository_package(), options);
    check(trusted.has_value(), "the trusted unit compiles");
    if (trusted) {
        check((*trusted)->profile == gs::TrustProfile::Trusted, "the trusted unit stays trusted");
        check((*trusted)->limits.max_scene_nodes == gs::loose_limits().max_scene_nodes,
              "the trusted row keeps its loose ceiling");
    }
}

void test_imports_and_registry_per_profile() {
    auto untrusted = gs::compile(kCard, gs::repository_package(), {});
    check(untrusted.has_value(), "the card compiles under untrusted");
    if (untrusted) {
        check((*untrusted)->times.package_files == 0,
              "untrusted reads no package source; the registry is the allow list");
    }
    gs::CompileOptions trusted_options;
    trusted_options.profile = gs::TrustProfile::Trusted;
    auto trusted = gs::compile(kCard, gs::repository_package(), trusted_options);
    check(trusted.has_value(), "the card compiles under trusted");
    if (trusted) {
        check((*trusted)->times.package_files > 0,
              "trusted lowers the package source instead of the registry");
    }

    constexpr std::string_view kUnknown =
        "import { NotAComponent } from \"tessera-ui/NotAComponent\";\n"
        "export function Probe() { return <NotAComponent />; }\n";
    auto denied = gs::compile(kUnknown, gs::repository_package(), {});
    check(!denied.has_value() && denied.error().code == "GENUI_COMPONENT_UNREGISTERED",
          "untrusted refuses an unregistered component with its named code");
}

void test_stylesheet_capabilities_per_profile() {
    const auto check_css = [](gs::TrustProfile profile, std::string_view css,
                              std::string_view expected) {
        gs::CompileOptions options;
        options.profile = profile;
        options.stylesheet = std::string(css);
        auto unit = gs::compile(kPlain, gs::repository_package(), options);
        check(!unit.has_value() && unit.error().code == expected,
              std::string(profile == gs::TrustProfile::Untrusted ? "untrusted: " : "trusted: ") +
                  std::string(expected) + " (got " +
                  (unit ? std::string("ok") : unit.error().code) + ")");
        return unit;
    };
    constexpr std::string_view kImport = "@import url(\"other.css\");";
    constexpr std::string_view kExternal =
        ".a { background-image: url(https://example.com/a.png); }";
    auto untrusted_import =
        check_css(gs::TrustProfile::Untrusted, kImport, "GENUI_CSS_IMPORT_DENIED");
    auto trusted_import = check_css(gs::TrustProfile::Trusted, kImport, "GENUI_CSS_IMPORT_DENIED");
    auto untrusted_url = check_css(gs::TrustProfile::Untrusted, kExternal, "GENUI_CSS_URL_DENIED");
    auto trusted_url = check_css(gs::TrustProfile::Trusted, kExternal, "GENUI_CSS_URL_DENIED");
    check(!untrusted_url &&
              untrusted_url.error().detail.find("untrusted profile") != std::string::npos,
          "the untrusted URL denial names the profile");
    check(!trusted_url &&
              trusted_url.error().detail.find("app's network policy") != std::string::npos,
          "the trusted URL denial names the app policy");
    (void)untrusted_import;
    (void)trusted_import;

    // A relative URL stays inside the host's content and is allowed under both profiles.
    for (const gs::TrustProfile profile :
         {gs::TrustProfile::Untrusted, gs::TrustProfile::Trusted}) {
        gs::CompileOptions options;
        options.profile = profile;
        options.stylesheet = ".a { background-image: url(images/a.png); }";
        auto unit = gs::compile(kPlain, gs::repository_package(), options);
        check(unit.has_value(), "a relative CSS URL is allowed");
    }
}

void test_service_capabilities_per_profile() {
    // Untrusted with no grant: the front end type-checks against the manifest, but the broker
    // refuses the method at call time with a named code.
    Rig refused = make_rig(gs::TrustProfile::Untrusted, gs::Grant{});
    if (refused.instance) {
        (void)refused.instance->click("Add");
        check(refused.broker->log().size() == 1 && !refused.broker->log().front().allowed &&
                  refused.broker->log().front().refusal_code == "GENUI_SERVICE_DENIED",
              "untrusted without a grant refuses the call as GENUI_SERVICE_DENIED");
    }

    // Untrusted with the method granted: the same call is allowed.
    gs::Grant granted;
    granted.methods["demo.book"] = {"add"};
    Rig allowed = make_rig(gs::TrustProfile::Untrusted, granted);
    if (allowed.instance) {
        (void)allowed.instance->click("Add");
        check(allowed.broker->log().size() == 1 && allowed.broker->log().front().allowed &&
                  allowed.broker->log().front().refusal_code.empty(),
              "untrusted with a grant allows the method");
    }

    // Trusted with the same empty grant: the app's services are used by manifest type.
    gs::Grant app_budget; // no per-method grants; only the frame budget
    Rig direct = make_rig(gs::TrustProfile::Trusted, app_budget);
    if (direct.instance) {
        (void)direct.instance->click("Add");
        check(direct.broker->log().size() == 1 && direct.broker->log().front().allowed,
              "trusted uses the manifest method without a per-method grant");
        check(direct.instance->unit()->profile == gs::TrustProfile::Trusted &&
                  gs::policy_for(direct.instance->unit()->profile).services ==
                      gs::ServiceAccess::ManifestDirect,
              "the trusted unit's fixed profile is what authorizes the call");
    }

    // Both profiles stay bounded by the per-frame call budget.
    Rig burst = make_rig(gs::TrustProfile::Trusted, gs::Grant{}, 1);
    if (burst.instance) {
        burst.broker->on_call(*burst.instance, "svc::book", "add", {eval::Value::of_int(1)});
        burst.broker->on_call(*burst.instance, "svc::book", "add", {eval::Value::of_int(2)});
        check(burst.broker->log().size() == 2 && burst.broker->log()[0].allowed &&
                  burst.broker->log()[1].refusal_code == "GENUI_SERVICE_BUDGET",
              "the per-frame budget refuses the second call as GENUI_SERVICE_BUDGET");
    }

    // A service nobody registered is a named denial under either profile.
    Rig bare = make_rig(gs::TrustProfile::Trusted, gs::Grant{}, 8, false);
    if (bare.instance) {
        bare.broker->on_call(*bare.instance, "svc::book", "add", {eval::Value::of_int(1)});
        check(!bare.broker->log().empty() &&
                  bare.broker->log().front().refusal_code == "GENUI_SERVICE_UNREGISTERED",
              "an unregistered service is GENUI_SERVICE_UNREGISTERED");
    }
}

// The URL-attribute path is the network row: both rows refuse it in this host, for the reason the
// matrix names.
void test_network_url_denials_name_the_profile() {
    constexpr std::string_view kUrl = "export function Probe() { return <Image "
                                      "src=\"https://example.com/a.png\" aria-label=\"x\" />; }\n";
    for (const gs::TrustProfile profile :
         {gs::TrustProfile::Untrusted, gs::TrustProfile::Trusted}) {
        auto unit = gs::compile(kUrl, gs::repository_package(), [&] {
            gs::CompileOptions options;
            options.profile = profile;
            return options;
        }());
        check(!unit.has_value() && unit.error().code == "GENUI_URL_DENIED",
              "an external URL attribute is GENUI_URL_DENIED");
        if (!unit) {
            const bool untrusted = profile == gs::TrustProfile::Untrusted;
            check(unit.error().detail.find(untrusted ? "untrusted profile"
                                                     : "app's network policy") != std::string::npos,
                  "the URL denial names the profile's network rule");
        }
    }
}

} // namespace

int main() {
    test_the_profile_matrix_is_fixed();
    test_the_budget_cannot_be_widened();
    test_imports_and_registry_per_profile();
    test_stylesheet_capabilities_per_profile();
    test_service_capabilities_per_profile();
    test_network_url_denials_name_the_profile();
    return finish("genui_spike_trust_tests");
}
