// SPDX-License-Identifier: MIT
//
// The offer decision (specification sections 3 and 6.3): the C++ form of
// scripts/release_client.py `plan_update`, with the same refusal rule ids. Both run the vectors in
// tests/unit/update/plan_vectors.json. The channel table is the app's own configuration, never
// read from the update source.
#pragma once

#include "tessera/appfw/update/error.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw::update {

struct Channel {
    std::string id;
    std::string consent = "prompt"; // onRestart | prompt | manual
};

struct Transition {
    std::string from;
    std::string to;
    std::string policy; // free | optIn | blocked
};

struct ChannelPolicy {
    std::vector<Channel> channels;
    std::vector<Transition> transitions;
    bool signed_downgrades = false;
    std::vector<std::string> update_hosts; // empty: any https host
};

// The table release/channels.json ships.
[[nodiscard]] ChannelPolicy default_channel_policy();
// Reads a channel file; every ordered pair of channels needs a transition row.
[[nodiscard]] std::expected<ChannelPolicy, UpdateError> parse_channel_policy(std::string_view json);

struct ReleaseView {
    std::string version;
    bool has_artifact = true; // for this platform
    bool has_signature = true;
};

struct PlanInput {
    std::string installed_channel;
    std::string installed_version;
    std::string target_channel; // empty: the installed channel
    bool consent = false;
    bool signature_verified = false;
    bool allow_downgrade = false;
};

enum class DecisionKind : std::uint8_t { UpToDate, Offer, Blocked };

struct UpdateDecision {
    DecisionKind kind = DecisionKind::Blocked;
    std::string reason = "none"; // the rule id of a refusal
    std::string version;
    std::string apply_mode; // the channel's consent mode, for an offer
    bool downgrade = false;
};

// `release` is the newest release of the target channel, or nothing.
[[nodiscard]] UpdateDecision plan_update(const ChannelPolicy& policy,
                                         const std::optional<ReleaseView>& release,
                                         const PlanInput& input);

struct ApplyAllowed {
    bool allowed = false;
    std::string detail; // the apply mode, or why not
};

// Section 3: no update while critical unsaved work is active.
[[nodiscard]] ApplyAllowed apply_allowed(const UpdateDecision& decision, bool unsaved_work_active);

// G-23: two failed launches roll back.
inline constexpr std::uint32_t kRollbackFailedLaunches = 2;

} // namespace tessera::appfw::update
