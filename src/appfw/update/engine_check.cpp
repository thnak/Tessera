// SPDX-License-Identifier: MIT

#include "tessera/appfw/update/engine.hpp"
#include "tessera/appfw/update/semver.hpp"

#include <algorithm>
#include <charconv>
#include <utility>

namespace tessera::appfw::update {
namespace {

[[nodiscard]] std::unexpected<UpdateError> fail(UpdateErrorCode code, std::string_view rule,
                                                std::string_view message) {
    return std::unexpected(UpdateError{code, std::string(rule), std::string(message)});
}

// Dotted numbers, compared component by component; a missing component is zero.
[[nodiscard]] bool older_than(std::string_view have, std::string_view need) noexcept {
    const auto next = [](std::string_view& text) {
        std::uint64_t value = 0;
        const auto read = std::from_chars(text.data(), text.data() + text.size(), value);
        text.remove_prefix(static_cast<std::size_t>(read.ptr - text.data()));
        if (!text.empty()) {
            text.remove_prefix(1);
        }
        return value;
    };
    while (!have.empty() || !need.empty()) {
        const std::uint64_t left = next(have);
        const std::uint64_t right = next(need);
        if (left != right) {
            return left < right;
        }
    }
    return false;
}

} // namespace

UpdateEngine::UpdateEngine(EngineConfig config, hal::FileSystem& files, UpdateHost& host,
                           UpdateSource& source)
    : config_(std::move(config)),
      files_(files),
      host_(host),
      source_(source) {
    config_.chunk_bytes = std::max<std::size_t>(config_.chunk_bytes, 1);
}

// Nothing: the source does not have the document.
std::expected<std::optional<SignedDocument>, UpdateError>
UpdateEngine::fetch_signed(const std::string& name, std::size_t limit,
                           const runtime::CancellationToken& token) {
    auto document = source_.read(name, 0, limit + 1, token);
    if (!document) {
        if (document.error().code == UpdateErrorCode::NotFound) {
            return std::optional<SignedDocument>{};
        }
        return std::unexpected(std::move(document.error()));
    }
    auto signature = source_.read(name + ".sig", 0, 256, token);
    if (!signature) {
        if (signature.error().code == UpdateErrorCode::NotFound) {
            return fail(UpdateErrorCode::BadSignature, "signature.missing", "unsigned document");
        }
        return std::unexpected(std::move(signature.error()));
    }
    if (document->size() > limit) {
        return fail(UpdateErrorCode::TooLarge, "source.size", "a document is over its limit");
    }
    return std::optional<SignedDocument>{
        SignedDocument{std::move(*document), std::move(*signature)}};
}

std::expected<TrustedKeys, UpdateError>
UpdateEngine::refresh_keys(const runtime::CancellationToken& token) {
    const auto state = load_state(config_.install, files_);
    if (!state) {
        return std::unexpected(state.error());
    }
    TrustedKeys trusted = trusted_keys(config_.install, *state);
    std::vector<SignedDocument> fresh;
    while (trusted.sequence < config_.install.key_sequence + kMaxRotations) {
        auto rotation = fetch_signed(
            "keys/rotation-" + std::to_string(trusted.sequence + 1) + ".json", 64 * 1024, token);
        if (!rotation) {
            return std::unexpected(std::move(rotation.error()));
        }
        if (!*rotation) {
            break;
        }
        auto next = apply_rotation(trusted, **rotation, config_.install.id);
        if (!next) {
            return std::unexpected(std::move(next.error()));
        }
        trusted = std::move(*next);
        fresh.push_back(std::move(**rotation));
    }
    if (!fresh.empty()) {
        const auto saved = update_state(
            config_.install, files_, host_,
            [&](UpdateState& current) -> std::expected<void, UpdateError> {
                current.rotations.insert(current.rotations.end(), fresh.begin(), fresh.end());
                while (current.rotations.size() > kMaxRotations) {
                    current.rotations.erase(current.rotations.begin()); // the oldest
                }
                return {};
            });
        if (!saved) {
            return std::unexpected(saved.error());
        }
    }
    return trusted;
}

std::expected<CheckResult, UpdateError>
UpdateEngine::check(const runtime::CancellationToken& token) {
    const InstallConfig& install = config_.install;
    if (!install.enabled) {
        return fail(UpdateErrorCode::Disabled, "update.disabled", "updates are off");
    }
    const auto state = load_state(install, files_);
    if (!state) {
        return std::unexpected(state.error());
    }
    const std::string installed_channel = state->channel.empty() ? install.channel : state->channel;
    const std::string target =
        config_.target_channel.empty() ? installed_channel : config_.target_channel;
    if (!valid_token(target) || !valid_token(install.platform)) {
        return fail(UpdateErrorCode::BadPath, "channels.id", "channel or platform is malformed");
    }
    const auto trusted = refresh_keys(token);
    if (!trusted) {
        return std::unexpected(trusted.error());
    }
    auto fetched = fetch_signed("manifests/" + target + "-" + install.platform + ".json",
                                kMaxManifestBytes, token);
    if (!fetched) {
        return std::unexpected(std::move(fetched.error()));
    }

    PlanInput input;
    input.installed_channel = installed_channel;
    input.installed_version = state->active_version;
    input.target_channel = target;
    input.consent = config_.channel_consent;
    std::optional<ReleaseView> release;
    Manifest manifest;
    if (*fetched) {
        // The signature first: no field is read before a trusted key vouched for the bytes.
        if (auto verified = verify_signature(SignedKind::Manifest, **fetched, trusted->keys);
            !verified) {
            return std::unexpected(std::move(verified.error()));
        }
        auto parsed = parse_manifest((*fetched)->document);
        if (!parsed) {
            return std::unexpected(std::move(parsed.error()));
        }
        manifest = std::move(*parsed);
        if (manifest.id != install.id || manifest.channel != target ||
            manifest.platform != install.platform) {
            return fail(UpdateErrorCode::BadManifest, "manifest.identity",
                        "the manifest is for another app, channel or platform");
        }
        release = ReleaseView{manifest.version};
        input.signature_verified = true;
        input.allow_downgrade =
            !manifest.downgrade_from.empty() && manifest.downgrade_from == state->active_version;
    }

    CheckResult result;
    result.decision = plan_update(config_.channels, release, input);
    if (result.decision.kind != DecisionKind::Offer) {
        return result;
    }
    const auto refuse = [&result](DecisionKind kind, const char* rule) {
        result.decision.kind = kind;
        result.decision.reason = rule;
        result.decision.apply_mode.clear();
        return result;
    };
    if (has_failed(*state, manifest.version)) {
        return refuse(DecisionKind::Blocked, "update.rolled-back");
    }
    // An old signed manifest served again must not undo a newer one already seen.
    const auto seen = SemVer::parse(highest_seen(*state, target));
    if (seen && !input.allow_downgrade && SemVer::parse(manifest.version)->compare(*seen) < 0) {
        return refuse(DecisionKind::Blocked, "channels.downgrade");
    }
    if (!manifest.min_os.empty() && !config_.os_version.empty() &&
        older_than(config_.os_version, manifest.min_os)) {
        return refuse(DecisionKind::UpToDate, "update.min-os");
    }
    const auto noted = update_state(
        install, files_, host_, [&](UpdateState& current) -> std::expected<void, UpdateError> {
            // A permitted downgrade starts the mark again, or later releases of the older line
            // would look replayed.
            if (result.decision.downgrade) {
                std::erase_if(current.highest,
                              [&](const auto& row) { return row.first == target; });
            }
            note_highest(current, target, manifest.version);
            return {};
        });
    if (!noted) {
        return std::unexpected(noted.error());
    }
    result.offer = Offer{std::move(manifest), std::move(**fetched)};
    return result;
}

} // namespace tessera::appfw::update
