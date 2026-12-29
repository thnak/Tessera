// SPDX-License-Identifier: MIT

#include "json_fields.hpp"
#include "tessera/appfw/update/manifest.hpp"
#include "tessera/appfw/update/semver.hpp"
#include "tessera/appfw/update/state.hpp"
#include "tessera/harness/json_write.hpp"

#include <algorithm>
#include <array>

namespace tessera::appfw::update {
namespace {

using harness::JsonValue;

[[nodiscard]] std::unexpected<UpdateError> corrupt() {
    return std::unexpected(UpdateError{UpdateErrorCode::StateCorrupt, "state.shape",
                                       "the updater state cannot be read"});
}

[[nodiscard]] JsonValue encode_ref(const SlotRef& ref) {
    return JsonValue::object({{"slot", JsonValue::string(std::string(slot_name(ref.slot)))},
                              {"version", JsonValue::string(ref.version)},
                              {"channel", JsonValue::string(ref.channel)}});
}

[[nodiscard]] std::optional<Slot> parse_slot(std::string_view text) {
    if (text == "a" || text == "b") {
        return text == "a" ? Slot::A : Slot::B;
    }
    return std::nullopt;
}

[[nodiscard]] bool decode_ref(const JsonValue* value, std::optional<SlotRef>& out) {
    if (value == nullptr) {
        return true;
    }
    JsonFields fields(*value);
    const auto slot = parse_slot(fields.text("slot"));
    SlotRef ref;
    ref.version = fields.text("version");
    ref.channel = fields.text("channel");
    if (!fields.complete() || !slot) {
        return false;
    }
    ref.slot = *slot;
    out = std::move(ref);
    return true;
}

[[nodiscard]] const JsonValue::Array* bounded_array(const JsonValue* value, std::size_t limit) {
    const auto* array = value == nullptr ? nullptr : value->as_array();
    return array != nullptr && array->size() <= limit ? array : nullptr;
}

} // namespace

std::expected<Slot, UpdateError> begin_stage(UpdateState& state) {
    if (state.pending) {
        return std::unexpected(
            UpdateError{UpdateErrorCode::Refused, "update.health-pending",
                        "the previous update has not passed its health check yet"});
    }
    state.staged.reset();
    state.previous.reset();
    state.consent = false;
    return other_slot(state.active);
}

void finish_stage(UpdateState& state, SlotRef staged, bool consent) {
    state.staged = std::move(staged);
    state.consent = consent;
}

BootAction boot_transition(UpdateState& state, bool staged_ok) {
    if (state.pending) {
        if (state.launches < kRollbackFailedLaunches) {
            ++state.launches;
            return BootAction::Launch;
        }
        if (state.failed.size() >= kMaxFailedVersions) {
            state.failed.erase(state.failed.begin());
        }
        state.failed.push_back(state.active_version);
        if (state.previous) {
            state.active = state.previous->slot;
            state.active_version = state.previous->version;
            state.channel = state.previous->channel;
        }
        state.previous.reset();
        state.pending = false;
        state.launches = 0;
        return BootAction::Rollback;
    }
    if (!state.staged || !state.consent) {
        return BootAction::Launch;
    }
    if (!staged_ok) {
        state.staged.reset();
        state.consent = false;
        return BootAction::Launch;
    }
    state.previous = SlotRef{state.active, state.active_version, state.channel};
    state.active = state.staged->slot;
    state.active_version = state.staged->version;
    state.channel = state.staged->channel;
    state.staged.reset();
    state.consent = false;
    state.pending = true;
    state.launches = 1;
    return BootAction::Apply;
}

bool confirm_health(UpdateState& state, std::string_view version) {
    if (!state.pending || state.active_version != version) {
        return false;
    }
    state.pending = false;
    state.launches = 0;
    return true;
}

bool has_failed(const UpdateState& state, std::string_view version) noexcept {
    return std::ranges::find(state.failed, version) != state.failed.end();
}

std::string highest_seen(const UpdateState& state, std::string_view channel) {
    for (const auto& [name, version] : state.highest) {
        if (name == channel) {
            return version;
        }
    }
    return {};
}

void note_highest(UpdateState& state, std::string_view channel, std::string_view version) {
    for (auto& [name, seen] : state.highest) {
        if (name == channel) {
            const auto next = SemVer::parse(version);
            const auto old = SemVer::parse(seen);
            if (next && (!old || next->compare(*old) > 0)) {
                seen = version;
            }
            return;
        }
    }
    if (state.highest.size() < 8) {
        state.highest.emplace_back(channel, version);
    }
}

std::expected<std::string, UpdateError> encode_state(const UpdateState& state) {
    JsonValue::Object root{
        {"stateVersion", JsonValue::integer(1)},
        {"active", JsonValue::string(std::string(slot_name(state.active)))},
        {"activeVersion", JsonValue::string(state.active_version)},
        {"channel", JsonValue::string(state.channel)},
        {"consent", JsonValue::boolean(state.consent)},
        {"pending", JsonValue::boolean(state.pending)},
        {"launches", JsonValue::integer(state.launches)},
    };
    if (state.previous) {
        root.emplace_back("previous", encode_ref(*state.previous));
    }
    if (state.staged) {
        root.emplace_back("staged", encode_ref(*state.staged));
    }
    JsonValue::Array failed;
    for (const std::string& version : state.failed) {
        failed.push_back(JsonValue::string(version));
    }
    JsonValue::Array highest;
    for (const auto& [channel, version] : state.highest) {
        highest.push_back(JsonValue::object(
            {{"channel", JsonValue::string(channel)}, {"version", JsonValue::string(version)}}));
    }
    JsonValue::Array rotations;
    for (const SignedDocument& rotation : state.rotations) {
        rotations.push_back(
            JsonValue::object({{"document", JsonValue::string(rotation.document)},
                               {"signature", JsonValue::string(rotation.signature)}}));
    }
    root.emplace_back("failed", JsonValue::array(std::move(failed)));
    root.emplace_back("highest", JsonValue::array(std::move(highest)));
    root.emplace_back("rotations", JsonValue::array(std::move(rotations)));
    auto text = harness::to_json(JsonValue::object(std::move(root)));
    if (!text) {
        return corrupt();
    }
    return std::move(*text);
}

std::expected<UpdateState, UpdateError> decode_state(std::string_view bytes) {
    const auto json = harness::parse_json(bytes, 8);
    if (!json) {
        return corrupt();
    }
    JsonFields fields(*json);
    UpdateState state;
    const std::uint64_t format = fields.number("stateVersion");
    const auto active = parse_slot(fields.text("active"));
    state.active_version = fields.text("activeVersion");
    state.channel = fields.text("channel");
    state.consent = fields.flag("consent", false);
    state.pending = fields.flag("pending", false);
    state.launches =
        static_cast<std::uint32_t>(std::min<std::uint64_t>(fields.number("launches"), 1000));
    const bool refs = decode_ref(fields.raw("previous", false), state.previous) &&
                      decode_ref(fields.raw("staged", false), state.staged);
    const auto* failed = bounded_array(fields.raw("failed", true), kMaxFailedVersions);
    const auto* highest = bounded_array(fields.raw("highest", true), 8);
    const auto* rotations = bounded_array(fields.raw("rotations", true), kMaxRotations);
    if (!fields.complete() || format != 1 || !active || !refs || failed == nullptr ||
        highest == nullptr || rotations == nullptr) {
        return corrupt();
    }
    state.active = *active;
    for (const JsonValue& version : *failed) {
        const auto text = version.as_string();
        if (!text) {
            return corrupt();
        }
        state.failed.emplace_back(*text);
    }
    for (const JsonValue& row : *highest) {
        JsonFields entry(row);
        std::string channel = entry.text("channel");
        std::string version = entry.text("version");
        if (!entry.complete()) {
            return corrupt();
        }
        state.highest.emplace_back(std::move(channel), std::move(version));
    }
    for (const JsonValue& row : *rotations) {
        JsonFields entry(row);
        SignedDocument rotation{entry.text("document"), entry.text("signature")};
        if (!entry.complete()) {
            return corrupt();
        }
        state.rotations.push_back(std::move(rotation));
    }
    return state;
}

std::string_view client_phase_name(ClientPhase phase) noexcept {
    constexpr std::array<std::string_view, 11> kNames = {
        "Idle",   "Checking", "UpToDate",    "Available", "Downloading", "Verifying",
        "Staged", "Applying", "HealthCheck", "Healthy",   "Rollback"};
    return kNames[static_cast<std::size_t>(phase)];
}

bool can_transition(ClientPhase from, ClientPhase to) noexcept {
    using P = ClientPhase;
    switch (from) {
    case P::Idle:
        return to == P::Checking;
    case P::Checking:
        return to == P::UpToDate || to == P::Available || to == P::Idle;
    case P::Available:
        return to == P::Downloading || to == P::Idle;
    case P::Downloading:
        return to == P::Verifying || to == P::Idle;
    case P::Verifying:
        return to == P::Staged || to == P::Idle;
    case P::Staged:
        return to == P::Applying || to == P::Idle;
    case P::Applying:
        return to == P::HealthCheck;
    case P::HealthCheck:
        return to == P::Healthy || to == P::Rollback;
    case P::UpToDate:
    case P::Healthy:
    case P::Rollback:
        return to == P::Checking;
    }
    return false;
}

} // namespace tessera::appfw::update
