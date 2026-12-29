// SPDX-License-Identifier: MIT

#include "tessera/appfw/storage.hpp"
#include "tessera/appfw/update/install.hpp"
#include "tessera/appfw/update/slot_files.hpp"
#include "tessera/harness/json_parse.hpp"

#include <utility>

namespace tessera::appfw::update {
namespace {

constexpr std::size_t kMaxStateBytes = 1024 * 1024;

[[nodiscard]] std::expected<void, UpdateError>
replace_file(hal::FileSystem& files, const std::string& path, std::string_view data) {
    const auto written = atomic_replace(files, path, data, hal::Durability::Durable, {}, 0);
    if (!written) {
        return std::unexpected(
            UpdateError{UpdateErrorCode::Io, "state.write", "cannot write the updater state"});
    }
    return {};
}

[[nodiscard]] std::string payload_member(hal::FileSystem& files, const std::string& slot_dir,
                                         std::string_view key) {
    const auto bytes = files.read(join_path(slot_dir, "payload.json"), kMaxManifestBytes);
    if (!bytes) {
        return {};
    }
    const auto json = harness::parse_json(*bytes, 8);
    const auto* value = json ? json->find(key) : nullptr;
    const auto text = value == nullptr ? std::nullopt : value->as_string();
    return std::string(text.value_or(std::string_view{}));
}

[[nodiscard]] UpdateState fresh_state(const InstallConfig& config, hal::FileSystem& files,
                                      Slot active) {
    UpdateState state;
    state.active = active;
    state.channel = config.channel;
    state.active_version = payload_member(files, slot_path(config.root, active), "version");
    return state;
}

[[nodiscard]] Slot current_slot(const InstallConfig& config, hal::FileSystem& files) {
    const auto text = files.read(join_path(config.root, "current"), 16);
    return text && text->starts_with("b") ? Slot::B : Slot::A;
}

[[nodiscard]] std::expected<void, UpdateError>
save_state(const InstallConfig& config, hal::FileSystem& files, const UpdateState& state) {
    const auto encoded = encode_state(state);
    if (!encoded) {
        return std::unexpected(encoded.error());
    }
    // state.json is the commit point. `current` only mirrors it and every boot rewrites it.
    if (auto saved = replace_file(files, join_path(config.root, "state.json"), *encoded); !saved) {
        return saved;
    }
    std::string current(slot_name(state.active));
    current.push_back('\n');
    return replace_file(files, join_path(config.root, "current"), current);
}

[[nodiscard]] std::expected<std::unique_ptr<HeldLock>, UpdateError>
state_lock(const InstallConfig& config, hal::FileSystem& files, UpdateHost& host) {
    if (const auto made = files.create_directory(config.root); !made) {
        return std::unexpected(file_error(made.error(), "install.root"));
    }
    return host.lock(join_path(config.root, "state.lock"));
}

[[nodiscard]] LaunchInfo launch_info(const InstallConfig& config, hal::FileSystem& files,
                                     const UpdateState& state) {
    LaunchInfo info;
    info.slot_dir = slot_path(config.root, state.active);
    info.version = state.active_version;
    const std::string executable = payload_member(files, info.slot_dir, "executable");
    if (valid_release_path(executable)) {
        info.executable = join_path(info.slot_dir, executable);
    }
    return info;
}

} // namespace

std::expected<UpdateState, UpdateError> load_state(const InstallConfig& config,
                                                   hal::FileSystem& files) {
    const auto bytes = files.read(join_path(config.root, "state.json"), kMaxStateBytes);
    if (bytes) {
        return decode_state(*bytes);
    }
    if (bytes.error().code != hal::FileErrorCode::NotFound) {
        return std::unexpected(file_error(bytes.error(), "state.read"));
    }
    return fresh_state(config, files, current_slot(config, files));
}

std::expected<void, UpdateError>
update_state(const InstallConfig& config, hal::FileSystem& files, UpdateHost& host,
             const std::function<std::expected<void, UpdateError>(UpdateState&)>& change) {
    const auto held = state_lock(config, files, host);
    if (!held) {
        return std::unexpected(held.error());
    }
    auto state = load_state(config, files);
    if (!state) {
        return std::unexpected(std::move(state.error()));
    }
    if (auto changed = change(*state); !changed) {
        return changed;
    }
    return save_state(config, files, *state);
}

TrustedKeys trusted_keys(const InstallConfig& config, const UpdateState& state) {
    TrustedKeys trusted{config.keys, config.key_sequence};
    // One that no longer applies (the build pins a newer key) is passed over.
    for (const SignedDocument& rotation : state.rotations) {
        if (auto next = apply_rotation(trusted, rotation, config.id)) {
            trusted = std::move(*next);
        }
    }
    return trusted;
}

std::expected<LaunchInfo, UpdateError> launch_boot(const InstallConfig& config,
                                                   hal::FileSystem& files, UpdateHost& host) {
    const auto held = state_lock(config, files, host);
    auto state = load_state(config, files);
    // Only a state that was read and makes no sense is rebuilt (around what `current` names). A
    // read that merely failed is left alone: overwriting it would forget a real one.
    const bool unreadable = !state && state.error().code != UpdateErrorCode::StateCorrupt;
    const bool corrupt = !state;
    if (corrupt) {
        state = fresh_state(config, files, current_slot(config, files));
    }
    if (!held || unreadable) {
        return launch_info(config, files, *state);
    }
    UpdateState next = *state;
    std::string rejected;
    bool staged_ok = false;
    const bool applying = !next.pending && next.staged && next.consent;
    if (applying && config.enabled) {
        const TrustedKeys trusted = trusted_keys(config, next);
        const auto manifest =
            verify_slot(files, slot_path(config.root, next.staged->slot), trusted.keys);
        if (!manifest) {
            rejected = manifest.error().rule;
        } else if (manifest->id != config.id || manifest->platform != config.platform ||
                   manifest->version != next.staged->version ||
                   manifest->channel != next.staged->channel) {
            rejected = "slot.identity";
        } else {
            staged_ok = true;
        }
    } else if (applying) {
        next.consent = false; // a disabled updater applies nothing
    }
    const BootAction action = boot_transition(next, staged_ok);
    // A launch that changes nothing writes nothing. With a state on disk, a `current` that a
    // crash left behind it is repaired.
    const auto before = encode_state(*state);
    const auto after = encode_state(next);
    const bool stale_current = files.exists(join_path(config.root, "state.json")) &&
                               current_slot(config, files) != next.active;
    const bool write = corrupt || stale_current || !before || !after || *before != *after;
    if (write && !save_state(config, files, next)) {
        // Nothing was committed (or only `current` is stale): run what the old state names,
        // unless state.json already holds the new one.
        const auto committed = load_state(config, files);
        return launch_info(config, files, committed ? *committed : *state);
    }
    LaunchInfo info = launch_info(config, files, next);
    info.action = action;
    info.rejected = std::move(rejected);
    return info;
}

std::expected<void, UpdateError> confirm_healthy(const InstallConfig& config,
                                                 hal::FileSystem& files, UpdateHost& host,
                                                 std::string_view version) {
    const auto state = load_state(config, files);
    if (state && !state->pending) {
        return {}; // the common start: nothing to write
    }
    return update_state(config, files, host,
                        [&](UpdateState& current) -> std::expected<void, UpdateError> {
                            if (current.pending && !confirm_health(current, version)) {
                                return std::unexpected(
                                    UpdateError{UpdateErrorCode::Refused, "update.health-version",
                                                "another version is under test"});
                            }
                            return {};
                        });
}

std::expected<void, UpdateError> approve_staged(const InstallConfig& config, hal::FileSystem& files,
                                                UpdateHost& host, bool unsaved_work_active) {
    return update_state(
        config, files, host, [&](UpdateState& state) -> std::expected<void, UpdateError> {
            if (!config.enabled) {
                return std::unexpected(
                    UpdateError{UpdateErrorCode::Disabled, "update.disabled", "updates are off"});
            }
            if (!state.staged) {
                return std::unexpected(UpdateError{UpdateErrorCode::Refused,
                                                   "update.nothing-staged", "nothing is staged"});
            }
            if (unsaved_work_active) {
                return std::unexpected(UpdateError{UpdateErrorCode::Refused, "update.unsaved-work",
                                                   "save or dismiss unsaved work before applying"});
            }
            state.consent = true;
            return {};
        });
}

} // namespace tessera::appfw::update
