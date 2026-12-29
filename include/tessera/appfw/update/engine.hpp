// SPDX-License-Identifier: MIT
//
// check and stage (specification section 3): the half that talks to a source. Both block, so call
// them from the background I/O lane (`UpdateClient` does). Applying is `launch_boot`, at the next
// launch.
#pragma once

#include "tessera/appfw/update/install.hpp"
#include "tessera/appfw/update/manifest.hpp"
#include "tessera/appfw/update/plan.hpp"
#include "tessera/appfw/update/policy.hpp"
#include "tessera/appfw/update/source.hpp"
#include "tessera/runtime/async.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <string>

namespace tessera::appfw::update {

struct EngineConfig {
    InstallConfig install;
    ChannelPolicy channels = default_channel_policy();
    std::string target_channel;   // empty: stay on the installed one
    std::string running_version;  // the version of this process; empty skips the check
    std::string os_version;       // "10.0.19045"; empty skips `minOs`
    bool auto_apply = false;      // apply at the next launch without asking
    bool channel_consent = false; // the user or an administrator asked for the channel move
    std::size_t chunk_bytes = std::size_t{1} << 20;
};

// Folds an enterprise policy into the configuration and the source it will use.
void apply_policy(const EnterprisePolicy& policy, EngineConfig& config, SourceConfig& source);

// An offered release, with the signed bytes it came from.
struct Offer {
    Manifest manifest;
    SignedDocument signed_manifest;
};

struct CheckResult {
    UpdateDecision decision;
    std::optional<Offer> offer; // present only when `decision` offers
};

using ProgressFn = std::function<void(std::uint64_t done, std::uint64_t total)>;

class UpdateEngine {
public:
    UpdateEngine(EngineConfig config, hal::FileSystem& files, UpdateHost& host,
                 UpdateSource& source);

    // Applies any new key rotation, fetches the channel's manifest, verifies it, decides.
    [[nodiscard]] std::expected<CheckResult, UpdateError>
    check(const runtime::CancellationToken& token);

    // Downloads into the inactive slot, resuming what an earlier call left, verifies every file
    // and marks the slot staged. The running version is never touched.
    [[nodiscard]] std::expected<void, UpdateError> stage(const Offer& offer,
                                                         const runtime::CancellationToken& token,
                                                         const ProgressFn& progress = {});

    [[nodiscard]] const EngineConfig& config() const noexcept {
        return config_;
    }

private:
    [[nodiscard]] std::expected<std::optional<SignedDocument>, UpdateError>
    fetch_signed(const std::string& name, std::size_t limit,
                 const runtime::CancellationToken& token);
    [[nodiscard]] std::expected<TrustedKeys, UpdateError>
    refresh_keys(const runtime::CancellationToken& token);
    [[nodiscard]] std::expected<void, UpdateError>
    fetch_file(const Manifest& manifest, const ManifestFile& file, const std::string& slot_dir,
               const runtime::CancellationToken& token,
               const std::function<void(std::uint64_t)>& received);
    [[nodiscard]] std::expected<void, UpdateError>
    append_missing(const std::string& relative, const std::string& part, std::uint64_t size,
                   const runtime::CancellationToken& token,
                   const std::function<void(std::uint64_t)>& received);

    EngineConfig config_;
    hal::FileSystem& files_;
    UpdateHost& host_;
    UpdateSource& source_;
};

} // namespace tessera::appfw::update
