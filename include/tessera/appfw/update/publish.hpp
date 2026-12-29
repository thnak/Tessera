// SPDX-License-Identifier: MIT
//
// The release side (`tessera_appfw_update_publish`): no app links this, so no app carries signing
// code. A release folder is self-contained and published by copying it (specification 6.4):
//
//   keys/rotation-<n>.json(.sig)
//   manifests/<channel>-<platform>.json(.sig)
//   releases/<version>/<platform>/<payload files>
//   channels.json, ledger.json            (optional, checked by verify)
#pragma once

#include "tessera/appfw/update/error.hpp"
#include "tessera/appfw/update/manifest.hpp"
#include "tessera/appfw/update/signature.hpp"
#include "tessera/hal/filesystem.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace tessera::appfw::update {

// The 32 secret bytes an Ed25519 key is derived from. Keep it off the build and update hosts.
using Seed = std::array<std::uint8_t, 32>;

[[nodiscard]] PublicKey public_key(const Seed& seed);
[[nodiscard]] SignedDocument sign_document(SignedKind kind, std::string document, const Seed& seed);

struct PublishRequest {
    std::string payload_dir; // a staged payload tree with payload.json
    std::string release_dir;
    std::string channel = "stable";
    bool security = false;
    std::string min_os;
    std::string notes_url;
    std::string downgrade_from;
};

// Copies the payload into the release folder and writes the signed channel manifest.
[[nodiscard]] std::expected<Manifest, UpdateError>
publish_release(const PublishRequest& request, const Seed& seed, hal::FileSystem& files);

// `tessera package verify`: every problem found, empty when the folder is good to copy. `keys`
// are the roots pinned in the app.
[[nodiscard]] std::vector<std::string> verify_release_folder(const std::string& release_dir,
                                                             std::span<const PublicKey> keys,
                                                             hal::FileSystem& files);

} // namespace tessera::appfw::update
