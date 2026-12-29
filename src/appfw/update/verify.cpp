// SPDX-License-Identifier: MIT

#include "tessera/appfw/update/install.hpp"
#include "tessera/appfw/update/plan.hpp"
#include "tessera/appfw/update/publish.hpp"
#include "tessera/appfw/update/semver.hpp"
#include "tessera/appfw/update/slot_files.hpp"
#include "tessera/harness/json_parse.hpp"

#include <algorithm>
#include <optional>
#include <set>
#include <utility>

namespace tessera::appfw::update {
namespace {

[[nodiscard]] std::optional<SignedDocument> read_signed(hal::FileSystem& files,
                                                        const std::string& path) {
    auto document = files.read(path, kMaxManifestBytes);
    auto signature = files.read(path + ".sig", 256);
    if (!document || !signature) {
        return std::nullopt;
    }
    return SignedDocument{std::move(*document), std::move(*signature)};
}

// The newest version the ledger records on a channel; nothing when it has none.
[[nodiscard]] std::string ledger_newest(const harness::JsonValue& ledger,
                                        const std::string& channel) {
    const auto* releases = ledger.find("releases");
    const auto* array = releases == nullptr ? nullptr : releases->as_array();
    std::string newest;
    for (std::size_t i = 0; array != nullptr && i < array->size(); ++i) {
        const auto* on = (*array)[i].find("channel");
        const auto* version = (*array)[i].find("version");
        if (on == nullptr || version == nullptr || on->as_string() != channel) {
            continue;
        }
        const auto next = SemVer::parse(version->as_string().value_or(""));
        const auto best = SemVer::parse(newest);
        if (next && (!best || next->compare(*best) > 0)) {
            newest = std::string(*version->as_string());
        }
    }
    return newest;
}

struct Verifier {
    const std::string& root;
    hal::FileSystem& files;
    std::vector<PublicKey> keys;
    std::vector<std::string> problems;
    std::string app_id;

    void report(const std::string& where, const std::string& what) {
        problems.push_back(where + ": " + what);
    }

    void rotations() {
        TrustedKeys trusted{keys, 0};
        for (;;) {
            const std::string name =
                "keys/rotation-" + std::to_string(trusted.sequence + 1) + ".json";
            const std::string path = join_path(root, name);
            if (!files.exists(path)) {
                break;
            }
            const auto rotation = read_signed(files, path);
            const auto parsed =
                rotation ? parse_rotation(rotation->document)
                         : std::expected<KeyRotation, UpdateError>(std::unexpected(UpdateError{}));
            auto next =
                parsed ? apply_rotation(trusted, *rotation, parsed->id)
                       : std::expected<TrustedKeys, UpdateError>(std::unexpected(UpdateError{}));
            if (!next) {
                report(name, "not signed by the previous keys, or malformed");
                break;
            }
            trusted = std::move(*next);
            if (trusted.sequence >= kMaxRotations) {
                break;
            }
        }
        keys = trusted.keys;
    }

    void payload(const std::string& name, const Manifest& manifest) {
        const std::string directory =
            join_path(root, "releases/" + manifest.version + "/" + manifest.platform);
        for (const ManifestFile& file : manifest.files) {
            const std::string path = join_path(directory, file.path);
            const auto size = files.size(path);
            const auto digest =
                size && *size == file.size
                    ? hash_file(files, path, {})
                    : std::expected<std::string, UpdateError>(std::unexpected(UpdateError{}));
            if (!digest || *digest != file.sha256) {
                report(name, "missing or altered file " + file.path);
            }
        }
    }

    void manifest(const std::string& file_name, const std::optional<ChannelPolicy>& channels,
                  const std::optional<harness::JsonValue>& ledger) {
        const std::string name = "manifests/" + file_name;
        const auto document = read_signed(files, join_path(root, name));
        if (!document) {
            report(name, "has no signature");
            return;
        }
        if (!verify_signature(SignedKind::Manifest, *document, keys)) {
            report(name, "is not signed by a trusted key");
            return;
        }
        const auto parsed = parse_manifest(document->document);
        if (!parsed) {
            report(name, parsed.error().message);
            return;
        }
        if (file_name != parsed->channel + "-" + parsed->platform + ".json") {
            report(name, "names another channel or platform than its file name");
        }
        if (!app_id.empty() && app_id != parsed->id) {
            report(name, "is for another app than the other manifests");
        }
        app_id = parsed->id;
        if (channels && std::ranges::find(channels->channels, parsed->channel, &Channel::id) ==
                            channels->channels.end()) {
            report(name, "channel is not in channels.json");
        }
        if (ledger && ledger_newest(*ledger, parsed->channel) != parsed->version) {
            report(name, "is not the newest ledger release of its channel");
        }
        payload(name, *parsed);
    }
};

} // namespace

std::vector<std::string> verify_release_folder(const std::string& release_dir,
                                               std::span<const PublicKey> keys,
                                               hal::FileSystem& files) {
    Verifier verifier{release_dir, files, {keys.begin(), keys.end()}, {}, {}};
    verifier.rotations();

    std::optional<ChannelPolicy> channels;
    if (const auto text = files.read(join_path(release_dir, "channels.json"), 64 * 1024); text) {
        auto parsed = parse_channel_policy(*text);
        if (parsed) {
            channels = std::move(*parsed);
        } else {
            verifier.report("channels.json", parsed.error().message);
        }
    }
    std::optional<harness::JsonValue> ledger;
    if (const auto text = files.read(join_path(release_dir, "ledger.json"), kMaxManifestBytes);
        text) {
        auto parsed = harness::parse_json(*text, 8);
        if (parsed) {
            ledger = std::move(*parsed);
        } else {
            verifier.report("ledger.json", "not strict JSON");
        }
    }

    std::size_t manifests = 0;
    if (const auto entries = files.list(join_path(release_dir, "manifests")); entries) {
        for (const hal::DirEntry& entry : *entries) {
            if (entry.name.ends_with(".json")) {
                ++manifests;
                verifier.manifest(entry.name, channels, ledger);
            }
        }
    }
    if (manifests == 0) {
        verifier.report("manifests", "no manifest in this folder");
    }
    return std::move(verifier.problems);
}

} // namespace tessera::appfw::update
