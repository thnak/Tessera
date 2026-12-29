// SPDX-License-Identifier: MIT

#include "tessera/appfw/update/manifest.hpp"
#include "tessera/appfw/update/plan.hpp"
#include "tessera/appfw/update/semver.hpp"
#include "tessera/harness/json_parse.hpp"

#include <algorithm>
#include <utility>

namespace tessera::appfw::update {
namespace {

[[nodiscard]] const Channel* find_channel(const ChannelPolicy& policy, std::string_view id) {
    const auto found = std::ranges::find(policy.channels, id, &Channel::id);
    return found == policy.channels.end() ? nullptr : &*found;
}

[[nodiscard]] const Transition* find_transition(const ChannelPolicy& policy, std::string_view from,
                                                std::string_view to) {
    for (const Transition& row : policy.transitions) {
        if (row.from == from && row.to == to) {
            return &row;
        }
    }
    return nullptr;
}

[[nodiscard]] UpdateDecision decide(DecisionKind kind, std::string reason, std::string version = {},
                                    bool downgrade = false) {
    return UpdateDecision{kind, std::move(reason), std::move(version), {}, downgrade};
}

[[nodiscard]] std::string member_text(const harness::JsonValue& object, std::string_view key) {
    const auto* value = object.find(key);
    const auto text = value == nullptr ? std::nullopt : value->as_string();
    return std::string(text.value_or(std::string_view{}));
}

[[nodiscard]] const harness::JsonValue::Array* member_array(const harness::JsonValue& object,
                                                            std::string_view key) {
    const auto* value = object.find(key);
    return value == nullptr ? nullptr : value->as_array();
}

[[nodiscard]] std::unexpected<UpdateError> bad_channels(std::string_view message) {
    return std::unexpected(
        UpdateError{UpdateErrorCode::BadManifest, "channels.shape", std::string(message)});
}

} // namespace

ChannelPolicy default_channel_policy() {
    ChannelPolicy policy;
    policy.channels = {{"stable", "prompt"}, {"beta", "prompt"}, {"nightly", "manual"}};
    policy.transitions = {{"stable", "beta", "optIn"},   {"stable", "nightly", "optIn"},
                          {"beta", "stable", "free"},    {"beta", "nightly", "optIn"},
                          {"nightly", "stable", "free"}, {"nightly", "beta", "free"}};
    return policy;
}

std::expected<ChannelPolicy, UpdateError> parse_channel_policy(std::string_view json) {
    const auto document = harness::parse_json(json, 8);
    if (!document || json.size() > 64 * 1024) {
        return bad_channels("the channel file is not bounded strict JSON");
    }
    const auto* channels = member_array(*document, "channels");
    const auto* transitions = member_array(*document, "transitions");
    if (channels == nullptr || channels->empty() || channels->size() > 8 ||
        transitions == nullptr || transitions->size() > 64) {
        return bad_channels("channels and transitions must be bounded arrays");
    }
    ChannelPolicy policy;
    for (const auto& row : *channels) {
        Channel channel{member_text(row, "id"), member_text(row, "consent")};
        if (!valid_token(channel.id) || find_channel(policy, channel.id) != nullptr ||
            (channel.consent != "onRestart" && channel.consent != "prompt" &&
             channel.consent != "manual")) {
            return bad_channels("a channel row is malformed or repeated");
        }
        policy.channels.push_back(std::move(channel));
    }
    for (const auto& row : *transitions) {
        Transition move{member_text(row, "from"), member_text(row, "to"),
                        member_text(row, "policy")};
        if (find_channel(policy, move.from) == nullptr ||
            find_channel(policy, move.to) == nullptr || move.from == move.to ||
            find_transition(policy, move.from, move.to) != nullptr ||
            (move.policy != "free" && move.policy != "optIn" && move.policy != "blocked")) {
            return bad_channels("a transition row is malformed or repeated");
        }
        policy.transitions.push_back(std::move(move));
    }
    const std::size_t count = policy.channels.size();
    if (policy.transitions.size() != count * (count - 1)) {
        return bad_channels("a channel move has no transition row");
    }
    if (const auto* downgrade = document->find("downgrade"); downgrade != nullptr) {
        policy.signed_downgrades = member_text(*downgrade, "policy") == "signed";
    }
    if (const auto* hosts = member_array(*document, "updateHosts"); hosts != nullptr) {
        for (const auto& host : *hosts) {
            const auto text = host.as_string();
            if (!text) {
                return bad_channels("updateHosts holds strings");
            }
            policy.update_hosts.emplace_back(*text);
        }
    }
    return policy;
}

UpdateDecision plan_update(const ChannelPolicy& policy, const std::optional<ReleaseView>& release,
                           const PlanInput& input) {
    const std::string& target =
        input.target_channel.empty() ? input.installed_channel : input.target_channel;
    const Channel* channel = find_channel(policy, target);
    if (channel == nullptr || find_channel(policy, input.installed_channel) == nullptr) {
        return decide(DecisionKind::Blocked, "channels.id");
    }
    if (target != input.installed_channel) {
        const Transition* row = find_transition(policy, input.installed_channel, target);
        if (row == nullptr || row->policy == "blocked") {
            return decide(DecisionKind::Blocked, "channels.transition");
        }
        if (row->policy == "optIn" && !input.consent) {
            return decide(DecisionKind::Blocked, "channels.transition-direction");
        }
    }
    if (!release || !release->has_artifact) {
        return decide(DecisionKind::UpToDate, "none");
    }
    const auto candidate = SemVer::parse(release->version);
    const auto installed = SemVer::parse(input.installed_version);
    if (!candidate || !installed) {
        return decide(DecisionKind::Blocked, "ledger.release");
    }
    const int order = candidate->compare(*installed);
    if (order == 0) {
        return decide(DecisionKind::UpToDate, "none", release->version);
    }
    if (order < 0 &&
        !(policy.signed_downgrades && input.allow_downgrade && input.signature_verified)) {
        return decide(DecisionKind::Blocked, "channels.downgrade", release->version, true);
    }
    if (!release->has_signature || !input.signature_verified) {
        return decide(DecisionKind::Blocked, "manifests.shape", release->version, order < 0);
    }
    UpdateDecision offer = decide(DecisionKind::Offer, "none", release->version, order < 0);
    offer.apply_mode = channel->consent;
    return offer;
}

ApplyAllowed apply_allowed(const UpdateDecision& decision, bool unsaved_work_active) {
    if (decision.kind != DecisionKind::Offer) {
        return {false, "nothing is staged"};
    }
    if (unsaved_work_active) {
        return {false, "save or dismiss unsaved work before applying"};
    }
    return {true, decision.apply_mode};
}

} // namespace tessera::appfw::update
