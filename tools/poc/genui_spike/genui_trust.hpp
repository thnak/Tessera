// SPDX-License-Identifier: MIT

#pragma once

#include "genui_types.hpp"

#include <cstdint>

// The two trust profiles as one fixed table (ADR-140 section 6, issue #1801).
//
// A unit's profile is chosen by the host when it loads the unit and is stored in the compiled
// unit; nothing at run time can change it. Every stage that used to ask "is this untrusted?"
// reads this table instead, so the matrix in docs/design/genui-spike.md and the code cannot drift.
namespace tessera::genui_spike {

// How far a unit may reach the network. Untrusted output reaches nothing unless the host grants
// that call through the broker; trusted output follows the app's own network policy.
enum class NetworkAccess : std::uint8_t {
    Denied = 0,   // untrusted: denied unless granted per origin
    AppPolicy = 1 // trusted: the app's policy decides (this host's policy denies external URLs)
};

// How a service call is authorized. The untrusted profile needs a per-method broker grant
// (ADR-122 decision 5); the trusted profile uses the app's services by the manifest type the front
// end already checked.
enum class ServiceAccess : std::uint8_t { BrokerGrants = 0, ManifestDirect = 1 };

// The budget class a profile runs under. Both are bounded; strict is the current default and loose
// is a multiple of it, never "unlimited".
enum class BudgetClass : std::uint8_t { Strict = 0, Loose = 1 };

struct TrustPolicy {
    TrustProfile profile = TrustProfile::Untrusted;
    NetworkAccess network = NetworkAccess::Denied;
    // Lower the package TSX (trusted) or use the build-generated registry allow list (untrusted).
    bool package_sources = false;
    bool registry_allow_list = true;
    // Run-time CSS: scoped under both profiles; the untrusted sheet attaches at an isolation
    // boundary so global rules stop at the unit (ADR-141 section 3).
    bool css_boundary = true;
    // An external `url()` is refused under both profiles here: untrusted by the profile, trusted
    // because this host's app network policy resolves no external URL. The matrix keeps them one
    // field so a host that does resolve URLs only has to change its policy.
    bool css_external_urls = false;
    // This host has no stylesheet import resolver, so `@import` is refused under both profiles.
    bool css_imports = false;
    ServiceAccess services = ServiceAccess::BrokerGrants;
    // The budget class this row runs under; `limits` is that class's ceiling.
    BudgetClass budgets = BudgetClass::Strict;
    // The budget ceiling of the profile. A host may narrow it (`tighten`), never widen it.
    SandboxLimits limits;
};

// The one profile table. Both rows are fixed constants; there is no setter and no widening path.
[[nodiscard]] TrustPolicy policy_for(TrustProfile profile);

// The tighter of two budgets, field by field. Zero means "no cap" on a field, so that side yields
// to the other; otherwise the smaller value wins. `tighten(requested, ceiling)` is how a host
// narrows a profile's budget and never widens it.
[[nodiscard]] SandboxLimits tighten(const SandboxLimits& requested, const SandboxLimits& ceiling);

// The strict (untrusted) and loose (trusted) ceilings. Loose multiplies every strict size and
// count cap and adds a finite stage deadline; it stays bounded.
[[nodiscard]] SandboxLimits strict_limits();
[[nodiscard]] SandboxLimits loose_limits();

} // namespace tessera::genui_spike
