// SPDX-License-Identifier: MIT
//
// The install layout and what the launcher and the running app do with it
// (specification section 6.5):
//
//   <root>/current          "a\n" or "b\n", a mirror of the state for the launcher
//   <root>/state.json       the updater's state; absent on a fresh install
//   <root>/slots/a|b/       one complete payload each, with payload.json
//
// Every function takes the state lock for its whole read-modify-write.
#pragma once

#include "tessera/appfw/update/error.hpp"
#include "tessera/appfw/update/host.hpp"
#include "tessera/appfw/update/signature.hpp"
#include "tessera/appfw/update/state.hpp"
#include "tessera/hal/filesystem.hpp"

#include <cstdint>
#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw::update {

// Fixed when the app is built: what it is and whom it trusts.
struct InstallConfig {
    std::string root;
    std::string id;       // the app id a manifest must name
    std::string platform; // "linux-x86_64", "windows-x86_64"
    std::string channel = "stable";
    std::vector<PublicKey> keys; // the pinned roots
    // The number of the last rotation `keys` already include: 0 for the first root. A build that
    // pins a rotated key sets it, or the old rotations in the release folder would not verify.
    std::uint64_t key_sequence = 0;
    bool enabled = true; // false: policy, a store, or a read-only package format
};

struct LaunchInfo {
    std::string slot_dir;
    std::string executable; // full path, inside slot_dir
    std::string version;
    BootAction action = BootAction::Launch;
    std::string rejected; // why a staged update was thrown away, or empty
};

[[nodiscard]] std::string slot_path(std::string_view root, Slot slot);
[[nodiscard]] std::string join_path(std::string_view directory, std::string_view name);

// The launcher's one call, before it starts the app (with the slot as working directory): applies
// a consented update, rolls a twice-failed one back, counts this launch. When another process
// holds the lock or the state cannot be written it launches what is current and changes nothing.
[[nodiscard]] std::expected<LaunchInfo, UpdateError>
launch_boot(const InstallConfig& config, hal::FileSystem& files, UpdateHost& host);

// The running app's health report, with its own version (the window driver makes it).
[[nodiscard]] std::expected<void, UpdateError> confirm_healthy(const InstallConfig& config,
                                                               hal::FileSystem& files,
                                                               UpdateHost& host,
                                                               std::string_view version);

// The user agreed to apply the staged update at the next launch.
[[nodiscard]] std::expected<void, UpdateError> approve_staged(const InstallConfig& config,
                                                              hal::FileSystem& files,
                                                              UpdateHost& host,
                                                              bool unsaved_work_active);

// The state as it is now (derived from `current` and payload.json on a fresh install).
[[nodiscard]] std::expected<UpdateState, UpdateError> load_state(const InstallConfig& config,
                                                                 hal::FileSystem& files);
// Lock, load, `change`, save. Nothing is written when `change` fails.
[[nodiscard]] std::expected<void, UpdateError>
update_state(const InstallConfig& config, hal::FileSystem& files, UpdateHost& host,
             const std::function<std::expected<void, UpdateError>(UpdateState&)>& change);

// The pinned keys with the stored rotations applied, each re-verified from the pinned root. A
// rotation that does not verify ends the chain.
[[nodiscard]] TrustedKeys trusted_keys(const InstallConfig& config, const UpdateState& state);

} // namespace tessera::appfw::update
