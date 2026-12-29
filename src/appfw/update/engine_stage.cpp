// SPDX-License-Identifier: MIT

#include "tessera/appfw/storage.hpp"
#include "tessera/appfw/update/engine.hpp"
#include "tessera/appfw/update/slot_files.hpp"
#include "tessera/ui/automation/sha256.hpp"

#include <algorithm>
#include <utility>

namespace tessera::appfw::update {
namespace {

[[nodiscard]] std::unexpected<UpdateError> fail(UpdateErrorCode code, std::string_view rule,
                                                std::string_view message) {
    return std::unexpected(UpdateError{code, std::string(rule), std::string(message)});
}

[[nodiscard]] std::expected<void, UpdateError>
write_marker(hal::FileSystem& files, const std::string& path, std::string_view data) {
    if (!atomic_replace(files, path, data, hal::Durability::Durable, {}, 0)) {
        return fail(UpdateErrorCode::Io, "slot.write", "cannot write the slot marker");
    }
    return {};
}

} // namespace

// Appends to `part` until it is `size` bytes long.
std::expected<void, UpdateError>
UpdateEngine::append_missing(const std::string& relative, const std::string& part,
                             std::uint64_t size, const runtime::CancellationToken& token,
                             const std::function<void(std::uint64_t)>& received) {
    const auto existing = files_.size(part);
    std::uint64_t have = existing ? *existing : 0;
    if (have > size) {
        if (auto removed = files_.remove(part); !removed) {
            return std::unexpected(file_error(removed.error(), "slot.write"));
        }
        have = 0;
    }
    if (size == 0) {
        if (auto written = files_.write(part, {}); !written) {
            return std::unexpected(file_error(written.error(), "slot.write"));
        }
    }
    received(have);
    while (have < size) {
        if (token.cancelled()) {
            return fail(UpdateErrorCode::Cancelled, "update.cancelled", "cancelled");
        }
        const auto want =
            static_cast<std::size_t>(std::min<std::uint64_t>(config_.chunk_bytes, size - have));
        const auto chunk = source_.read(relative, have, want, token);
        if (!chunk) {
            return std::unexpected(chunk.error());
        }
        if (chunk->empty() || chunk->size() > want) {
            return fail(UpdateErrorCode::HashMismatch, "source.truncated",
                        "the source's file does not have the signed size");
        }
        if (auto appended = files_.append(part, *chunk); !appended) {
            return std::unexpected(file_error(appended.error(), "slot.write"));
        }
        have += chunk->size();
        received(chunk->size());
    }
    return {};
}

std::expected<void, UpdateError>
UpdateEngine::fetch_file(const Manifest& manifest, const ManifestFile& file,
                         const std::string& slot_dir, const runtime::CancellationToken& token,
                         const std::function<void(std::uint64_t)>& received) {
    const std::string path = join_path(slot_dir, file.path);
    const std::string part = path + ".part";
    // Kept from an earlier attempt and already whole.
    if (const auto size = files_.size(path); size && *size == file.size) {
        if (const auto digest = hash_file(files_, path, token); digest && *digest == file.sha256) {
            received(file.size);
            return {};
        }
    }
    const std::string relative =
        "releases/" + manifest.version + "/" + manifest.platform + "/" + file.path;
    // A resumed part that turns out wrong gets one more try from the start.
    const bool resumed = files_.exists(part);
    for (int attempt = 0;; ++attempt) {
        if (auto got = append_missing(relative, part, file.size, token, received); !got) {
            return got;
        }
        if (auto flushed = files_.flush(part); !flushed) {
            return std::unexpected(file_error(flushed.error(), "slot.write"));
        }
        const auto digest = hash_file(files_, part, token);
        if (!digest) {
            return std::unexpected(digest.error());
        }
        if (*digest == file.sha256) {
            break;
        }
        if (auto removed = files_.remove(part); !removed) {
            return std::unexpected(file_error(removed.error(), "slot.write"));
        }
        if (!resumed || attempt > 0) {
            return fail(UpdateErrorCode::HashMismatch, "slot.verify",
                        "a downloaded file does not have the signed digest");
        }
    }
    if (auto moved = files_.replace(part, path); !moved) {
        return std::unexpected(file_error(moved.error(), "slot.write"));
    }
    if (file.executable || file.path == manifest.executable) {
        return host_.make_executable(path);
    }
    return {};
}

std::expected<void, UpdateError> UpdateEngine::stage(const Offer& offer,
                                                     const runtime::CancellationToken& token,
                                                     const ProgressFn& progress) {
    const InstallConfig& install = config_.install;
    if (!install.enabled) {
        return fail(UpdateErrorCode::Disabled, "update.disabled", "updates are off");
    }
    const auto state = load_state(install, files_);
    if (!state) {
        return std::unexpected(state.error());
    }
    // The caller could have built the offer: check it again.
    const TrustedKeys trusted = trusted_keys(install, *state);
    if (auto verified = verify_signature(SignedKind::Manifest, offer.signed_manifest, trusted.keys);
        !verified) {
        return std::unexpected(std::move(verified.error()));
    }
    const auto manifest = parse_manifest(offer.signed_manifest.document);
    if (!manifest) {
        return std::unexpected(manifest.error());
    }
    if (manifest->id != install.id || manifest->platform != install.platform) {
        return fail(UpdateErrorCode::BadManifest, "manifest.identity",
                    "the manifest is for another app or platform");
    }
    if (const auto made = files_.create_directory(join_path(install.root, "slots")); !made) {
        return std::unexpected(file_error(made.error(), "slot.write"));
    }
    const auto downloading = host_.lock(join_path(install.root, "stage.lock"));
    if (!downloading) {
        return std::unexpected(downloading.error());
    }

    Slot target = Slot::B;
    bool already = false;
    auto begun = update_state(
        install, files_, host_, [&](UpdateState& current) -> std::expected<void, UpdateError> {
            if (!config_.running_version.empty() &&
                current.active_version != config_.running_version) {
                return fail(UpdateErrorCode::Refused, "update.restart-first",
                            "another version was applied since this process started");
            }
            if (current.staged && current.staged->version == manifest->version &&
                current.staged->channel == manifest->channel &&
                verify_slot(files_, slot_path(install.root, current.staged->slot), trusted.keys)) {
                already = true;
                return {};
            }
            const auto slot = begin_stage(current);
            if (!slot) {
                return std::unexpected(slot.error());
            }
            target = *slot;
            return {};
        });
    if (!begun || already) {
        return begun;
    }

    const std::string slot_dir = slot_path(install.root, target);
    const std::string staging = join_path(slot_dir, kSlotStaging);
    const std::string digest =
        ui::automation::to_hex(ui::automation::sha256(offer.signed_manifest.document));
    const auto previous = files_.read(staging, 128);
    if (!previous || *previous != digest) {
        if (auto wiped = wipe_slot(files_, slot_dir); !wiped) {
            return wiped;
        }
        if (auto made = files_.create_directory(slot_dir); !made) {
            return std::unexpected(file_error(made.error(), "slot.write"));
        }
        if (auto marked = write_marker(files_, staging, digest); !marked) {
            return marked;
        }
    }

    std::uint64_t total = 0;
    for (const ManifestFile& file : manifest->files) {
        total += file.size;
    }
    std::uint64_t done = 0;
    const auto received = [&](std::uint64_t bytes) {
        done = std::min(total, done + bytes);
        if (progress) {
            progress(done, total);
        }
    };
    for (const ManifestFile& file : manifest->files) {
        if (auto got = fetch_file(*manifest, file, slot_dir, token, received); !got) {
            return got;
        }
    }

    // The slot's own signed manifest goes last: without it the slot is not a release.
    if (auto marked = write_marker(files_, join_path(slot_dir, kSlotSignature),
                                   offer.signed_manifest.signature);
        !marked) {
        return marked;
    }
    if (auto marked = write_marker(files_, join_path(slot_dir, kSlotManifest),
                                   offer.signed_manifest.document);
        !marked) {
        return marked;
    }
    if (const auto verified = verify_slot(files_, slot_dir, trusted.keys); !verified) {
        // Something else is in the slot: the next attempt starts from an empty one.
        if (auto wiped = wipe_slot(files_, slot_dir); !wiped) {
            return wiped;
        }
        return std::unexpected(verified.error());
    }
    const auto* channel = &manifest->channel;
    bool consent = config_.auto_apply;
    for (const Channel& row : config_.channels.channels) {
        if (row.id == *channel && row.consent == "manual") {
            consent = false;
        }
    }
    return update_state(
        install, files_, host_, [&](UpdateState& current) -> std::expected<void, UpdateError> {
            finish_stage(current, SlotRef{target, manifest->version, manifest->channel}, consent);
            return {};
        });
}

} // namespace tessera::appfw::update
