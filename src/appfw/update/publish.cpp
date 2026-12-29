// SPDX-License-Identifier: MIT

#include "tessera/appfw/update/install.hpp"
#include "tessera/appfw/update/publish.hpp"
#include "tessera/appfw/update/slot_files.hpp"
#include "tessera/harness/json_parse.hpp"

#include <utility>

extern "C" {
#include "monocypher-ed25519.h"
}

namespace tessera::appfw::update {
namespace {

constexpr std::size_t kMaxFileBytes = std::size_t{1} << 30;

[[nodiscard]] std::unexpected<UpdateError> fail(std::string_view rule, std::string message) {
    return std::unexpected(
        UpdateError{UpdateErrorCode::Refused, std::string(rule), std::move(message)});
}

struct KeyPair {
    std::array<std::uint8_t, 64> secret{};
    PublicKey public_bytes{};

    explicit KeyPair(Seed seed) {
        // Monocypher wipes the seed it is given: a copy.
        crypto_ed25519_key_pair(secret.data(), public_bytes.data(), seed.data());
    }
};

[[nodiscard]] std::expected<void, UpdateError> walk(hal::FileSystem& files,
                                                    const std::string& directory,
                                                    const std::string& prefix, std::size_t depth,
                                                    std::vector<std::string>& out) {
    const auto entries = files.list(directory);
    if (!entries) {
        return std::unexpected(file_error(entries.error(), "publish.list"));
    }
    for (const hal::DirEntry& entry : *entries) {
        const std::string name = prefix + entry.name;
        if (entry.is_file) {
            out.push_back(name);
        } else if (depth >= kMaxPathDepth || out.size() > kMaxManifestFiles) {
            return fail("publish.tree", "the payload tree is too deep or too large");
        } else if (auto inner =
                       walk(files, join_path(directory, entry.name), name + "/", depth + 1, out);
                   !inner) {
            return inner;
        }
    }
    return {};
}

[[nodiscard]] std::expected<void, UpdateError>
write_signed(hal::FileSystem& files, const std::string& path, const SignedDocument& document) {
    // The signature first, so a half-copied pair never verifies as something older.
    if (auto written = files.write(path + ".sig", document.signature); !written) {
        return std::unexpected(file_error(written.error(), "publish.write"));
    }
    if (auto written = files.write(path, document.document); !written) {
        return std::unexpected(file_error(written.error(), "publish.write"));
    }
    return {};
}

} // namespace

PublicKey public_key(const Seed& seed) {
    return KeyPair(seed).public_bytes;
}

SignedDocument sign_document(SignedKind kind, std::string document, const Seed& seed) {
    const KeyPair pair(seed);
    const std::string input = signing_input(kind, document);
    Signature signature{};
    crypto_ed25519_sign(signature.data(), pair.secret.data(),
                        reinterpret_cast<const std::uint8_t*>(input.data()), input.size());
    return SignedDocument{std::move(document), to_hex(signature) + "\n"};
}

std::expected<Manifest, UpdateError> publish_release(const PublishRequest& request,
                                                     const Seed& seed, hal::FileSystem& files) {
    const auto payload =
        files.read(join_path(request.payload_dir, "payload.json"), kMaxManifestBytes);
    const auto json = harness::parse_json(payload ? *payload : std::string(), 8);
    if (!json) {
        return fail("publish.payload", "payload.json is missing or not strict JSON");
    }
    const auto text = [&](std::string_view key) {
        const auto* value = json->find(key);
        const auto read = value == nullptr ? std::nullopt : value->as_string();
        return std::string(read.value_or(std::string_view{}));
    };
    Manifest manifest;
    manifest.id = text("id");
    manifest.version = text("version");
    manifest.platform = text("platform");
    manifest.executable = text("executable");
    manifest.channel = request.channel;
    manifest.security = request.security;
    manifest.min_os = request.min_os;
    manifest.notes_url = request.notes_url;
    manifest.downgrade_from = request.downgrade_from;
    if (!valid_token(manifest.platform) || !valid_token(manifest.channel)) {
        return fail("publish.payload", "platform or channel is malformed");
    }

    std::vector<std::string> names;
    if (auto walked = walk(files, request.payload_dir, {}, 0, names); !walked) {
        return std::unexpected(std::move(walked.error()));
    }
    for (const std::string& name : names) {
        if (!valid_release_path(name)) {
            return std::unexpected(UpdateError{UpdateErrorCode::BadPath, "manifest.path",
                                               "a payload file name is not allowed: " + name});
        }
        const auto bytes = files.read(join_path(request.payload_dir, name), kMaxFileBytes);
        const auto digest = hash_file(files, join_path(request.payload_dir, name), {});
        if (!bytes || !digest) {
            return fail("publish.payload", "cannot read " + name);
        }
        manifest.files.push_back({name, bytes->size(), *digest, name == manifest.executable});
    }
    auto encoded = encode_manifest(manifest);
    if (!encoded) {
        return std::unexpected(std::move(encoded.error()));
    }
    // What the publisher signs is what a client accepts.
    if (const auto parsed = parse_manifest(*encoded); !parsed) {
        return std::unexpected(parsed.error());
    }

    const std::string release =
        join_path(request.release_dir, "releases/" + manifest.version + "/" + manifest.platform);
    for (const ManifestFile& file : manifest.files) {
        const std::string to = join_path(release, file.path);
        if (files.exists(to)) {
            // A published version never changes under a client that is downloading it.
            const auto digest = hash_file(files, to, {});
            if (!digest || *digest != file.sha256) {
                return fail("publish.immutable", "this version was published with other bytes");
            }
            continue;
        }
        const auto bytes = files.read(join_path(request.payload_dir, file.path), kMaxFileBytes);
        if (!bytes || !files.write(to, *bytes)) {
            return fail("publish.write", "cannot copy " + file.path);
        }
    }
    const std::string manifests = join_path(request.release_dir, "manifests");
    if (const auto made = files.create_directory(manifests); !made) {
        return std::unexpected(file_error(made.error(), "publish.write"));
    }
    const std::string path =
        join_path(manifests, manifest.channel + "-" + manifest.platform + ".json");
    if (auto written = write_signed(files, path,
                                    sign_document(SignedKind::Manifest, std::move(*encoded), seed));
        !written) {
        return std::unexpected(std::move(written.error()));
    }
    return manifest;
}

} // namespace tessera::appfw::update
