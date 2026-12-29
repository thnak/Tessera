// SPDX-License-Identifier: MIT
//
// What the updater remembers (`<root>/state.json`) and the only transitions it makes. They are
// pure, so each one is saved as a single atomic replace: a crash leaves the state before or the
// state after, never something in between.
#pragma once

#include "tessera/appfw/update/error.hpp"
#include "tessera/appfw/update/plan.hpp"
#include "tessera/appfw/update/signature.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::appfw::update {

inline constexpr std::size_t kMaxRotations = 16;
inline constexpr std::size_t kMaxFailedVersions = 16;

enum class Slot : std::uint8_t { A, B };

[[nodiscard]] constexpr std::string_view slot_name(Slot slot) noexcept {
    return slot == Slot::A ? "a" : "b";
}
[[nodiscard]] constexpr Slot other_slot(Slot slot) noexcept {
    return slot == Slot::A ? Slot::B : Slot::A;
}

struct SlotRef {
    Slot slot = Slot::A;
    std::string version;
    std::string channel;
};

struct UpdateState {
    Slot active = Slot::A;
    std::string active_version;
    std::string channel;
    std::optional<SlotRef> previous; // the rollback target while `pending`
    std::optional<SlotRef> staged;   // complete and verified, waiting to be applied
    bool consent = false;            // the staged update may be applied at the next launch
    bool pending = false;            // applied, no health confirmation yet
    std::uint32_t launches = 0;      // launches of the pending version
    std::vector<std::string> failed; // versions that were rolled back
    std::vector<std::pair<std::string, std::string>> highest; // channel, highest version offered
    std::vector<SignedDocument> rotations;
};

enum class BootAction : std::uint8_t { Launch, Apply, Rollback };

// The slot the next stage may write. Forgets any staged update and the previous version: that slot
// is about to be overwritten. Refused while a health check is pending.
[[nodiscard]] std::expected<Slot, UpdateError> begin_stage(UpdateState& state);
void finish_stage(UpdateState& state, SlotRef staged, bool consent);
// One launcher start. `staged_ok` is the result of verifying the staged slot (ignored when there
// is nothing to apply). Applying and counting a launch happen in the same state write.
[[nodiscard]] BootAction boot_transition(UpdateState& state, bool staged_ok);
// The running app drew its first frame. False when `version` is not the one under test.
[[nodiscard]] bool confirm_health(UpdateState& state, std::string_view version);

[[nodiscard]] bool has_failed(const UpdateState& state, std::string_view version) noexcept;
[[nodiscard]] std::string highest_seen(const UpdateState& state, std::string_view channel);
void note_highest(UpdateState& state, std::string_view channel, std::string_view version);

[[nodiscard]] std::expected<std::string, UpdateError> encode_state(const UpdateState& state);
[[nodiscard]] std::expected<UpdateState, UpdateError> decode_state(std::string_view bytes);

// The client's progress (specification section 6.1), with the same transition table as
// scripts/release_client.py.
enum class ClientPhase : std::uint8_t {
    Idle,
    Checking,
    UpToDate,
    Available,
    Downloading,
    Verifying,
    Staged,
    Applying,
    HealthCheck,
    Healthy,
    Rollback,
};
[[nodiscard]] std::string_view client_phase_name(ClientPhase phase) noexcept;
[[nodiscard]] bool can_transition(ClientPhase from, ClientPhase to) noexcept;

} // namespace tessera::appfw::update
