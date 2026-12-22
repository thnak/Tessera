// SPDX-License-Identifier: MIT

#include "genui_trust.hpp"

#include <algorithm>

namespace tessera::genui_spike {
namespace {

// A loose cap is a bounded multiple of the strict one, not "zero means unlimited".
constexpr std::size_t kLooseFactor = 4;
// A trusted unit still gets a stage deadline; the untrusted default leaves it to the host's clock.
constexpr std::uint64_t kLooseStageNs = 5'000'000'000;

std::size_t tighter(std::size_t a, std::size_t b) {
    if (a == 0) {
        return b;
    }
    if (b == 0) {
        return a;
    }
    return std::min(a, b);
}

} // namespace

SandboxLimits strict_limits() {
    return SandboxLimits{};
}

SandboxLimits loose_limits() {
    SandboxLimits loose = SandboxLimits{};
    loose.max_source_bytes = loose.max_source_bytes * kLooseFactor;
    loose.max_tokens = loose.max_tokens * kLooseFactor;
    loose.max_nesting_depth = loose.max_nesting_depth * kLooseFactor;
    loose.max_components = loose.max_components * kLooseFactor;
    loose.max_scene_nodes = loose.max_scene_nodes * kLooseFactor;
    loose.max_scene_depth = loose.max_scene_depth * kLooseFactor;
    loose.max_value_bytes = loose.max_value_bytes * kLooseFactor;
    loose.max_handler_steps = loose.max_handler_steps * kLooseFactor;
    loose.max_handler_depth = loose.max_handler_depth * kLooseFactor;
    loose.max_build_steps = loose.max_build_steps * kLooseFactor;
    loose.max_effect_runs = loose.max_effect_runs * kLooseFactor;
    loose.max_unit_files = loose.max_unit_files * kLooseFactor;
    loose.max_unit_graph_bytes = loose.max_unit_graph_bytes * kLooseFactor;
    loose.max_stylesheet_bytes = loose.max_stylesheet_bytes * kLooseFactor;
    loose.max_stage_ns = kLooseStageNs;
    return loose;
}

SandboxLimits tighten(const SandboxLimits& requested, const SandboxLimits& ceiling) {
    SandboxLimits out;
    out.max_source_bytes = tighter(requested.max_source_bytes, ceiling.max_source_bytes);
    out.max_tokens = tighter(requested.max_tokens, ceiling.max_tokens);
    out.max_nesting_depth = tighter(requested.max_nesting_depth, ceiling.max_nesting_depth);
    out.max_components = tighter(requested.max_components, ceiling.max_components);
    out.max_scene_nodes = tighter(requested.max_scene_nodes, ceiling.max_scene_nodes);
    out.max_scene_depth = tighter(requested.max_scene_depth, ceiling.max_scene_depth);
    out.max_value_bytes = tighter(requested.max_value_bytes, ceiling.max_value_bytes);
    out.max_handler_steps = tighter(requested.max_handler_steps, ceiling.max_handler_steps);
    out.max_handler_depth = tighter(requested.max_handler_depth, ceiling.max_handler_depth);
    out.max_build_steps = tighter(requested.max_build_steps, ceiling.max_build_steps);
    out.max_effect_runs = tighter(requested.max_effect_runs, ceiling.max_effect_runs);
    out.max_unit_files = tighter(requested.max_unit_files, ceiling.max_unit_files);
    out.max_unit_graph_bytes =
        tighter(requested.max_unit_graph_bytes, ceiling.max_unit_graph_bytes);
    out.max_stylesheet_bytes =
        tighter(requested.max_stylesheet_bytes, ceiling.max_stylesheet_bytes);
    out.max_stage_ns = tighter(requested.max_stage_ns, ceiling.max_stage_ns);
    return out;
}

TrustPolicy policy_for(TrustProfile profile) {
    TrustPolicy policy;
    policy.profile = profile;
    if (profile == TrustProfile::Untrusted) {
        policy.network = NetworkAccess::Denied;
        policy.package_sources = false;
        policy.registry_allow_list = true;
        policy.css_boundary = true;
        policy.css_external_urls = false;
        policy.css_imports = false;
        policy.services = ServiceAccess::BrokerGrants;
        policy.budgets = BudgetClass::Strict;
        policy.limits = strict_limits();
        return policy;
    }
    policy.network = NetworkAccess::AppPolicy;
    policy.package_sources = true;
    policy.registry_allow_list = false;
    policy.css_boundary = false;
    policy.css_external_urls = false; // the app's network policy resolves no external URL
    policy.css_imports = false;       // this host has no stylesheet import resolver
    policy.services = ServiceAccess::ManifestDirect;
    policy.budgets = BudgetClass::Loose;
    policy.limits = loose_limits();
    return policy;
}

} // namespace tessera::genui_spike
